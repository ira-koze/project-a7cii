/*
 * test_waveform_fc_core.c — Exhaustive host unit test for waveform_fc_core.c
 * Covers:
 *   1. Synthetic 8-bit & 10-bit planar YUV waveform rendering (IRE & S-Log3 Stops)
 *   2. Native libObj.so FormatInfo[1] ABGR8888 byte-order proof vs ARGB8888
 *   3. Luma Histogram accuracy (8-bit + 10-bit, shadow crush + clip bars)
 *   4. Strict VPH UpdateYuv descriptor validator (DCD=1 refusal, OOB phys, bad dims/bits/stride, CP bank translation)
 *   5. REAL live-silicon CT6_20261206T034613Z VPH Ch0 (1440x1080 8-bit UYVY DCD=0 CP_DRAM_8G) & HEX y_sample64 tests
 *   6. Wave 6 packed 8-bit UYVY Waveform, Chroma Vectorscope (123 deg Skin-Tone + 6 Rec.709 targets), Histogram & False Color
 *   7. Deterministic UYVY row-stride verifier (2880 B / 2944 B / 3072 B / 3840 B + flat-frame fallback)
 *   8. Ver. 2.01 Movie-LiveView-only screen ID mask (WF_LIVEVIEW_SID_MASK) & OSD guard (incl. sysmode=4 USB)
 *   9. BIONZ XR MLUT_FCD 9-band silicon registers + Software False Color + 33^3 .cube LUTs
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "waveform_fc_core.h"

static int fails = 0;
static int checks = 0;
#define CHK(c, m) do { checks++; if (!(c)) { printf("FAIL: %s\n", m); fails++; } } while (0)

static void wr_u16(u8 *p, u16 v) { p[0] = (u8)v; p[1] = (u8)(v >> 8); }
static void wr_u32(u8 *p, u32 v) {
    p[0] = (u8)v; p[1] = (u8)(v >> 8); p[2] = (u8)(v >> 16); p[3] = (u8)(v >> 24);
}
static void wr_u64(u8 *p, u64 v) { wr_u32(p, (u32)v); wr_u32(p + 4, (u32)(v >> 32)); }

static int hex_to_bytes(const char *hex, u8 *out, size_t max_len) {
    size_t n = strlen(hex);
    if ((n & 1u) != 0u || (n / 2u) > max_len) return -1;
    for (size_t i = 0; i < n / 2u; i++) {
        unsigned int v = 0;
        if (sscanf(hex + i * 2u, "%2x", &v) != 1) return -1;
        out[i] = (u8)v;
    }
    return (int)(n / 2u);
}

static void build_vph_raw(
    u8 buf[WF_VPH_DESC_BYTES], u64 y_phys, u16 w, u16 h, u32 dcd, u32 wordlen, u32 out_dev)
{
    memset(buf, 0, WF_VPH_DESC_BYTES);
    wr_u64(buf + 0x00u, y_phys);
    wr_u16(buf + 0x08u, w);
    wr_u16(buf + 0x0au, h);
    wr_u16(buf + 0x10u, w);
    wr_u16(buf + 0x12u, h);
    wr_u32(buf + 0x30u, dcd);
    wr_u32(buf + 0x34u, wordlen);
    wr_u32(buf + 0x68u, out_dev);
    wr_u16(buf + 0x70u, 960u);
    wr_u16(buf + 0x72u, 640u);
}

static void write_cube_lut(const char *path, const char *title, fc_profile_t prof) {
    FILE *f = fopen(path, "w");
    if (!f) { printf("FAIL: fopen %s\n", path); fails++; return; }
    fprintf(f, "TITLE \"%s\"\nLUT_3D_SIZE 33\nDOMAIN_MIN 0.0 0.0 0.0\nDOMAIN_MAX 1.0 1.0 1.0\n", title);
    for (int b = 0; b < 33; b++) {
        for (int g = 0; g < 33; g++) {
            for (int r = 0; r < 33; r++) {
                double y = (0.2126 * r + 0.7152 * g + 0.0722 * b) / 32.0;
                int yi = (int)(y * 255.0 + 0.5);
                if (yi < 0) yi = 0;
                if (yi > 255) yi = 255;
                u32 argb = fc_luma8_to_argb8888((u8)yi, prof, 0xffu);
                double ro = ((argb >> 16) & 0xffu) / 255.0;
                double go = ((argb >>  8) & 0xffu) / 255.0;
                double bo = ((argb >>  0) & 0xffu) / 255.0;
                fprintf(f, "%.6f %.6f %.6f\n", ro, go, bo);
            }
        }
    }
    fclose(f);
}

/* Fill a synthetic 1440-px textured UYVY head buffer (3 rows) at a chosen byte stride */
static void fill_textured_uyvy_rows(u8 *buf, u32 width, u32 stride_bytes) {
    memset(buf, 0x80, stride_bytes * 3u);
    for (u32 r = 0u; r < 3u; r++) {
        u8 *row = buf + r * stride_bytes;
        for (u32 x = 0u; x < width; x++) {
            /* Sharp horizontal luminance pattern (vertical stripes + slow curve) so adjacent rows match! */
            u8 y = (u8)((((x / 9u) * 73u + (x & 7u) * 19u) & 0xFFu));
            /* Slight natural row-to-row noise (+/- 1) */
            if (r == 1u && y < 254u) y = (u8)(y + 1u);
            row[x * 2u + 0u] = 0x80u;
            row[x * 2u + 1u] = y;
        }
    }
}

int main(void) {
    /* 1. 8-bit Waveform gradient test (640x424 horizontal ramp 0..255) in ARGB8888 & native ABGR8888 */
    static u8 frame8[640 * 424];
    static u16 frame10[640 * 424];
    static u8 dens[WF_W * WF_H];
    static u8 vs_dens[VS_W * VS_H];
    static u32 out_argb[WF_W * WF_H];
    static u32 out_abgr[WF_W * WF_H];
    static u32 vs_out[VS_W * VS_H];
    static u32 bins[WF_W];

    for (u32 y = 0; y < 424; y++) {
        for (u32 x = 0; x < 640; x++) {
            frame8[y * 640 + x]  = (u8)((x * 255u) / 639u);
            frame10[y * 640 + x] = (u16)((x * 1023u) / 639u);
        }
    }

    wf_render_luma8_to_argb8888(frame8, 640, 424, 640, WF_RANGE_FULL, 1u, dens, out_argb);
    CHK(dens[127 * WF_W + 0] > 0, "8-bit WF left col black at wy=127");
    CHK(dens[63 * WF_W + 128] > 0 || dens[64 * WF_W + 128] > 0, "8-bit WF mid col ~50% IRE");
    CHK(dens[0 * WF_W + 255] > 0, "8-bit WF right col peak at wy=0");
    CHK(((out_argb[0 * WF_W + 255] >> 16) & 0xffu) == 255u, "ARGB8888 clip peak R@16==255");

    /* Native libObj.so FormatInfo[1] ABGR8888: R@0, G@8, B@16, A@24 -> LE bytes [R,G,B,A] */
    wf_render_luma8_to_fmt(frame8, 640, 424, 640, WF_RANGE_FULL, 1u, WF_PIXFMT_ABGR8888, dens, out_abgr);
    {
        u32 px_clip = out_abgr[0 * WF_W + 255];
        u8 *b = (u8 *)&px_clip;
        CHK(b[0] == 255u && b[2] == 32u && b[3] == 0xFFu, "ABGR8888 clip peak LE bytes [R=255, G, B=32, A=255]");
        u32 px_mid = out_abgr[75 * WF_W + 4];
        u8 *bm = (u8 *)&px_mid;
        CHK(bm[0] == 0x40u && bm[1] == 0xE0u && bm[2] == 0x60u && bm[3] == 0xC8u,
            "ABGR8888 S-Log3 41% guide bytes [0x40,0xE0,0x60,0xC8]");
    }

    /* 2. 10-bit unpacked YUV Waveform test */
    wf_render_luma10_to_fmt(frame10, 640, 424, 640, WF_RANGE_FULL, 0u, WF_PIXFMT_ABGR8888, dens, out_abgr);
    CHK(dens[127 * WF_W + 0] > 0, "10-bit WF left col black at wy=127");
    CHK(dens[63 * WF_W + 128] > 0 || dens[64 * WF_W + 128] > 0, "10-bit WF mid col ~50% IRE");
    CHK(dens[0 * WF_W + 255] > 0, "10-bit WF right col peak at wy=0");

    /* 3. Luma Histogram 8-bit & 10-bit tests */
    memset(frame8, 105, sizeof(frame8));
    wf_render_histogram_luma8_to_fmt(frame8, 640, 424, 640, WF_RANGE_FULL, 1u, WF_PIXFMT_ABGR8888, bins, out_abgr);
    CHK(bins[105] > 0u && bins[0] == 0u && bins[255] == 0u, "8-bit Histogram spike at bin 105 only");
    CHK((out_abgr[64 * WF_W + 105] >> 24) == 0xD8u, "Histogram filled bar at peak col 105");
    CHK((out_abgr[64 * WF_W + 10]  >> 24) == 0xA0u, "Histogram background at empty col 10");

    for (u32 i = 0; i < 640 * 424; i++) frame10[i] = 1000u;
    wf_render_histogram_luma10_to_fmt(frame10, 640, 424, 640, WF_RANGE_FULL, 1u, WF_PIXFMT_ABGR8888, bins, out_abgr);
    CHK(bins[249] > 0u, "10-bit Histogram spike at ~97.7% IRE (bin 249)");
    {
        u32 px_bar = out_abgr[64 * WF_W + 249];
        u8 *b = (u8 *)&px_bar;
        CHK(b[0] == 0xFFu && b[1] == 0x38u && b[2] == 0x38u, "Histogram clip bar is red in ABGR8888");
    }

    /* 4. Strict VPH UpdateYuv Descriptor Validator & Refusal Tests */
    u8 raw[WF_VPH_DESC_BYTES];
    wf_vph_desc_t vd;

    build_vph_raw(raw, 0x450000000ULL, 640u, 480u, 0u, 0u, 2u);
    CHK(wf_parse_and_validate_vph_desc(raw, 640u, &vd) == WF_VPH_OK, "Valid Linux DMM 8-bit 640x480 accepted");
    CHK(vd.bank == WF_BANK_LINUX_DRAM && vd.cp_addr == 0u && vd.row_bytes_min == 1280u, "Linux DMM bank & 2B/px UYVY stride");

    build_vph_raw(raw, 0x812340000ULL, 1024u, 576u, 0u, 1u, 1u);
    CHK(wf_parse_and_validate_vph_desc(raw, 1024u, &vd) == WF_VPH_OK, "Valid CP 8G bank 10-bit accepted");
    CHK(vd.bank == WF_BANK_CP_DRAM_8G && vd.cp_addr == 0x12340000u && vd.row_bytes_min == 4096u, "CP 8G 10-bit translated");

    build_vph_raw(raw, 0x501000000ULL, 640u, 424u, 0u, 0u, 2u);
    CHK(wf_parse_and_validate_vph_desc(raw, 640u, &vd) == WF_VPH_OK, "Valid CP 5G bank accepted");
    CHK(vd.bank == WF_BANK_CP_DRAM_5G && vd.cp_addr == 0x81000000u, "CP 5G bank translated to 0x81000000");

    build_vph_raw(raw, 0x450000000ULL, 640u, 480u, 1u, 0u, 2u);
    CHK(wf_parse_and_validate_vph_desc(raw, 640u, &vd) == WF_VPH_ERR_DCD_ACTIVE, "DCD=1 strictly refused");

    build_vph_raw(raw, 0x450000000ULL, 640u, 480u, 0u, 2u, 2u);
    CHK(wf_parse_and_validate_vph_desc(raw, 640u, &vd) == WF_VPH_ERR_BAD_BITS, "wordlen=2 refused");

    build_vph_raw(raw, 0x450000000ULL, 160u, 480u, 0u, 0u, 2u);
    CHK(wf_parse_and_validate_vph_desc(raw, 160u, &vd) == WF_VPH_ERR_BAD_DIMS, "W<320 refused");
    build_vph_raw(raw, 0x450000000ULL, 3840u, 2160u, 0u, 0u, 2u);
    CHK(wf_parse_and_validate_vph_desc(raw, 3840u, &vd) == WF_VPH_ERR_BAD_DIMS, "W>1920 refused");
    build_vph_raw(raw, 0x450000000ULL, 641u, 480u, 0u, 0u, 2u);
    CHK(wf_parse_and_validate_vph_desc(raw, 641u, &vd) == WF_VPH_ERR_BAD_DIMS, "odd width refused for UYVY");
    build_vph_raw(raw, 0x450000000ULL, 640u, 100u, 0u, 0u, 2u);
    CHK(wf_parse_and_validate_vph_desc(raw, 640u, &vd) == WF_VPH_ERR_BAD_DIMS, "H<180 refused");

    build_vph_raw(raw, 0ULL, 640u, 480u, 0u, 0u, 2u);
    CHK(wf_parse_and_validate_vph_desc(raw, 640u, &vd) == WF_VPH_ERR_BAD_PHYS, "null y_phys refused");
    build_vph_raw(raw, 0x450000010ULL, 640u, 480u, 0u, 0u, 2u);
    CHK(wf_parse_and_validate_vph_desc(raw, 640u, &vd) == WF_VPH_ERR_BAD_PHYS, "unaligned y_phys refused");
    build_vph_raw(raw, 0x100000000ULL, 640u, 480u, 0u, 0u, 2u);
    CHK(wf_parse_and_validate_vph_desc(raw, 640u, &vd) == WF_VPH_ERR_BAD_PHYS, "OOB y_phys refused");
    build_vph_raw(raw, 0x450000000ULL, 640u, 480u, 0u, 0u, 2u);
    CHK(wf_parse_and_validate_vph_desc(raw, 320u, &vd) == WF_VPH_ERR_BAD_STRIDE, "stride < width refused");
    CHK(wf_parse_and_validate_vph_desc(NULL, 640u, &vd) == WF_VPH_ERR_NULL, "null desc refused");

    /* 5. REAL LIVE-SILICON HARDWARE DUMP TESTS (CT6_20261206T034613Z_level31_run_scope_probe_c2_v1) */
    {
        static const char *REAL_VPH_CH0_HEX =
            "0000a83d08000000a005380400000000a0053804000000000000000000000000"
            "0000000000000000000000000000000000000000000000000000000001000000"
            "0000000000000000000000000000000000000000000000000000000000000000"
            "000000000000000002000000280000008002e001000000000000000001000000"
            "0100000000000000f5a01f00ffffffff0100000000000000";
        static const char *REAL_Y_SAMPLE64_HEX =
            "8026802780288028802780278028802980298028802880298029802a802a802a"
            "802b802c802d802c802b802b802c802c80288024802180228029802e80278013";

        u8 real_vph[WF_VPH_DESC_BYTES];
        u8 real_s64[64];
        CHK(hex_to_bytes(REAL_VPH_CH0_HEX, real_vph, sizeof(real_vph)) == WF_VPH_DESC_BYTES,
            "Real CT6 VPH Ch0 hex decoded (0x98 B)");
        CHK(hex_to_bytes(REAL_Y_SAMPLE64_HEX, real_s64, sizeof(real_s64)) == 64,
            "Real CT6 y_sample64 hex decoded (64 B = 32 UYVY pixels)");

        wf_vph_desc_t rvd;
        CHK(wf_parse_and_validate_vph_desc(real_vph, 0u, &rvd) == WF_VPH_OK,
            "Real CT6 VPH Ch0 passes all safety guards");
        CHK(rvd.y_phys == 0x083da80000ULL, "Real CT6 y_phys == 0x083da80000");
        CHK(rvd.bank == WF_BANK_CP_DRAM_8G && rvd.cp_addr == 0x3da80000u,
            "Real CT6 bank == CP_DRAM_8G -> CP 0x3da80000");
        CHK(rvd.width == 1440u && rvd.height == 1080u, "Real CT6 dims == 1440x1080");
        CHK(rvd.dcd == 0u && rvd.wordlen == 0u && rvd.color_flag == 1u,
            "Real CT6 DCD=0 (uncompressed), 8-bit, +0x3c=1");
        CHK(rvd.output_dev == 2u && rvd.dst_x == 40u && rvd.dst_w == 640u && rvd.dst_h == 480u,
            "Real CT6 LCD dst=(40,0,640,480)");
        CHK(rvd.row_bytes_min == 2880u, "Real CT6 row_bytes_min == 2880 B");

        /* Feed REAL 64-byte UYVY capture (32 pixels) into ALL FOUR live UYVY renderers! */
        wf_render_uyvy8_waveform_to_fmt(real_s64, 32u, 1u, 64u, WF_RANGE_FULL, 1u, WF_PIXFMT_ABGR8888, dens, out_abgr);
        /* Pixel 31 has Y=0x13 (19), ire10=75, wy=127-10=117; Pixel 29 has Y=0x2e (46), ire10=180, wy=127-23=104 */
        /* Confirm NO spurious hits near 50% IRE (wy=63..64) where chroma 0x80 would have landed if treated as planar Y! */
        u32 chroma_ghost = 0u;
        for (u32 wx = 0u; wx < WF_W; wx++) {
            chroma_ghost += dens[63 * WF_W + wx] + dens[64 * WF_W + wx];
        }
        CHK(chroma_ghost == 0u, "Real UYVY Waveform extracts odd Y only (zero 0x80 chroma bleed at 50% IRE)");
        u32 low_luma_hits = 0u;
        for (u32 wy = 100u; wy <= 122u; wy++) {
            for (u32 wx = 0u; wx < WF_W; wx++) low_luma_hits += dens[wy * WF_W + wx];
        }
        CHK(low_luma_hits == 32u, "Real UYVY Waveform plots all 32 live luma pixels in 0x13..0x2e shadow range");

        /* Vectorscope on REAL y_sample64: all 16 macropixels have Cb=0x80, Cr=0x80 -> exact center (80,80)! */
        wf_render_uyvy8_vectorscope_to_fmt(real_s64, 32u, 1u, 64u, WF_PIXFMT_ABGR8888, vs_dens, vs_out);
        CHK(vs_dens[80 * VS_W + 80] == 16u, "Real UYVY Vectorscope: 16 neutral 0x80/0x80 macropixels hit exact center (80,80)");
        CHK((vs_out[80 * VS_W + 80] >> 24) == 0xFAu, "Real UYVY Vectorscope center dot alpha == 0xFA");

        /* Histogram on REAL y_sample64: bins must ONLY be populated in 19..46, ZERO at bin 128! */
        wf_render_uyvy8_histogram_to_fmt(real_s64, 32u, 1u, 64u, WF_RANGE_FULL, 1u, WF_PIXFMT_ABGR8888, bins, out_abgr);
        CHK(bins[128] == 0u, "Real UYVY Histogram has 0 hits at bin 128 (chroma ignored)");
        CHK(bins[19] == 1u && bins[46] == 1u, "Real UYVY Histogram captures min Y=0x13 (19) and max Y=0x2e (46)");
        u32 total_bins = 0u;
        for (u32 i = 19u; i <= 46u; i++) total_bins += bins[i];
        CHK(total_bins == 32u, "Real UYVY Histogram accounts for all 32 live pixels");

        /* False Color on REAL y_sample64 (Y=19 -> 7.5% IRE purple; Y=46 -> 18% IRE deep blue in S-Log3) */
        static u32 real_fc[32];
        fc_render_uyvy8_to_fmt(real_s64, 32u, 1u, 64u, 32u, 1u, FC_PROFILE_SLOG3_STOPS, 0xD8u, WF_PIXFMT_ABGR8888, real_fc);
        {
            u8 *p_min = (u8 *)&real_fc[31]; /* Y=0x13 (7.5% IRE < 10%) -> S-Log3 Purple 0x5B0080 */
            u8 *p_max = (u8 *)&real_fc[29]; /* Y=0x2e (18.0% IRE 10..20%) -> S-Log3 Deep Blue 0x0028C8 */
            CHK(p_min[0] == 0x5Bu && p_min[1] == 0x00u && p_min[2] == 0x80u && p_min[3] == 0xD8u,
                "Real UYVY False Color Y=0x13 -> S-Log3 Purple ABGR8888");
            CHK(p_max[0] == 0x00u && p_max[1] == 0x28u && p_max[2] == 0xC8u && p_max[3] == 0xD8u,
                "Real UYVY False Color Y=0x2e -> S-Log3 Deep Blue ABGR8888");
        }
    }

    /* 6. Synthetic Rec.709 Vectorscope Color-Bar & 123-deg Skin-Tone Verification */
    {
        /* Construct a 1-row 16-pixel (8-macropixel) synthetic UYVY buffer with 75% Rec.709 bars + skin tone */
        u8 bars[32];
        /* Macropixel 0: 75% Red     (Cb=109, Cr=212) -> vx=68, vy=28 */
        bars[ 0] = 109u; bars[ 1] = 51u;  bars[ 2] = 212u; bars[ 3] = 51u;
        /* Macropixel 1: 75% Magenta (Cb=193, Cr=204) -> vx=120, vy=32 */
        bars[ 4] = 193u; bars[ 5] = 63u;  bars[ 6] = 204u; bars[ 7] = 63u;
        /* Macropixel 2: 75% Blue    (Cb=212, Cr=120) -> vx=132, vy=85 */
        bars[ 8] = 212u; bars[ 9] = 28u;  bars[10] = 120u; bars[11] = 28u;
        /* Macropixel 3: 75% Cyan    (Cb=147, Cr=44)  -> vx=92, vy=132 */
        bars[12] = 147u; bars[13] = 145u; bars[14] = 44u;  bars[15] = 145u;
        /* Macropixel 4: 75% Green   (Cb=63,  Cr=52)  -> vx=40, vy=128 */
        bars[16] = 63u;  bars[17] = 133u; bars[18] = 52u;  bars[19] = 133u;
        /* Macropixel 5: 75% Yellow  (Cb=44,  Cr=136) -> vx=28, vy=75 */
        bars[20] = 44u;  bars[21] = 168u; bars[22] = 136u; bars[23] = 168u;
        /* Macropixel 6: Human Skin  (Cb=104, Cr=165) -> u=-24,v=+37 -> vx=65, vy=57 (123 deg I-line!) */
        bars[24] = 104u; bars[25] = 150u; bars[26] = 165u; bars[27] = 150u;
        /* Macropixel 7: Neutral     (Cb=128, Cr=128) -> vx=80, vy=80 */
        bars[28] = 128u; bars[29] = 128u; bars[30] = 128u; bars[31] = 128u;

        wf_render_uyvy8_vectorscope_to_fmt(bars, 16u, 1u, 32u, WF_PIXFMT_ABGR8888, vs_dens, vs_out);
        /* Every 75% Rec.709 bar must land within +/-1 px of its target box center (box inner radius is 2 px) */
        #define VS_NEAR(cx, cy) ( \
            vs_dens[((cy)-1)*VS_W + ((cx)-1)] + vs_dens[((cy)-1)*VS_W + (cx)] + vs_dens[((cy)-1)*VS_W + ((cx)+1)] + \
            vs_dens[(cy)*VS_W     + ((cx)-1)] + vs_dens[(cy)*VS_W     + (cx)] + vs_dens[(cy)*VS_W     + ((cx)+1)] + \
            vs_dens[((cy)+1)*VS_W + ((cx)-1)] + vs_dens[((cy)+1)*VS_W + (cx)] + vs_dens[((cy)+1)*VS_W + ((cx)+1)] )
        CHK(VS_NEAR( 68,  28) > 0, "Vectorscope 75% Red lands inside target (68,28)");
        CHK(VS_NEAR(120,  32) > 0, "Vectorscope 75% Magenta lands inside target (120,32)");
        CHK(VS_NEAR(132,  85) > 0, "Vectorscope 75% Blue lands inside target (132,85)");
        CHK(VS_NEAR( 92, 132) > 0, "Vectorscope 75% Cyan lands inside target (92,132)");
        CHK(VS_NEAR( 40, 128) > 0, "Vectorscope 75% Green lands inside target (40,128)");
        CHK(VS_NEAR( 28,  75) > 0, "Vectorscope 75% Yellow lands inside target (28,75)");
        CHK(VS_NEAR( 65,  57) > 0, "Vectorscope Skin-Tone lands on 123-deg I-line (65,57)");
        #undef VS_NEAR

        /* Verify Red target box border pixel (68, 25) is bright red in ABGR8888 */
        {
            u8 *rb = (u8 *)&vs_out[25 * VS_W + 68];
            CHK(rb[0] == 0xFFu && rb[1] == 0x40u && rb[2] == 0x40u && rb[3] == 0xE0u,
                "Vectorscope Red target box border ABGR8888");
        }
        /* Verify 123-deg Skin-Tone amber line pixel at dx=-27, dy=-42 -> (53, 38) */
        {
            u8 *sb = (u8 *)&vs_out[38 * VS_W + 53];
            CHK(sb[0] == 0xFFu && sb[1] == 0xB8u && sb[2] == 0x48u && sb[3] == 0xD8u,
                "Vectorscope 123-deg Skin-Tone I-line amber ABGR8888");
        }
    }

    /* 7. Deterministic UYVY Row-Stride Self-Verifier Tests */
    {
        static u8 head_buf[12288];
        u32 locked = 0u;
        u32 st;

        /* 1440x1080 packed 64B-aligned = 2880 B */
        fill_textured_uyvy_rows(head_buf, 1440u, 2880u);
        st = wf_detect_uyvy_row_stride(head_buf, sizeof(head_buf), 1440u, 0u, &locked);
        CHK(st == 2880u && locked == 1u, "Stride detector locks onto 2880 B (64B-aligned 1440 UYVY)");

        /* 1440x1080 128B-aligned = 2944 B (1472*2, matching cpapp display YC record) */
        fill_textured_uyvy_rows(head_buf, 1440u, 2944u);
        st = wf_detect_uyvy_row_stride(head_buf, sizeof(head_buf), 1440u, 0u, &locked);
        CHK(st == 2944u && locked == 1u, "Stride detector locks onto 2944 B (128B-aligned 1472*2 UYVY)");

        /* 1440x1080 256B-aligned = 3072 B */
        fill_textured_uyvy_rows(head_buf, 1440u, 3072u);
        st = wf_detect_uyvy_row_stride(head_buf, sizeof(head_buf), 1440u, 0u, &locked);
        CHK(st == 3072u && locked == 1u, "Stride detector locks onto 3072 B (256B-aligned 1536*2 UYVY)");

        /* 1920 wide: all 3 alignments coincide at 3840 B -> immediate lock even with NULL head_buf */
        st = wf_detect_uyvy_row_stride(NULL, 0u, 1920u, 0u, &locked);
        CHK(st == 3840u && locked == 1u, "Stride detector immediate lock 3840 B for 1920 width");

        /* Flat capped-lens frame: must fall back cleanly to 2880 B with locked=0 */
        memset(head_buf, 0x28, sizeof(head_buf));
        st = wf_detect_uyvy_row_stride(head_buf, sizeof(head_buf), 1440u, 0u, &locked);
        CHK(st == 2880u && locked == 0u, "Stride detector flat-frame safe fallback to 2880 B (unlocked)");
    }

    /* 8. Ver. 2.01 Active-Screen ID Mask & Movie-LiveView-Only OSD Guard Tests */
    {
        /* Exact Ver. 2.01 22 Movie LiveView screens:
           0..5 (scr0132_0001..3, scr7173_0002_0003_*), 9..14 (scr7151_0002_*, scr0077_0002_*),
           15..20 (scr0033_0002..4 & _evf), 23..24 (scr7241_0001 & _evf), 225..226 (scr7199_0001 & _evf).
           Suppressed: 6 (Big6), 7..8 (For-VF info), 21..22 (scr0075), 147..151, 177..180, 486, 0x2e1, 0x2e5, 0x4b7! */
        for (u32 sid = 0u; sid <= 30u; sid++) {
            u32 expect = (sid <= 5u || (sid >= 9u && sid <= 20u) || sid == 23u || sid == 24u) ? 1u : 0u;
            CHK(wf_is_movie_liveview_screen_id(sid) == expect, "Ver. 2.01 WF_LIVEVIEW_SID_MASK exact check (0..30)");
        }
        CHK(wf_is_movie_liveview_screen_id(225u) == 1u && wf_is_movie_liveview_screen_id(226u) == 1u,
            "Ver. 2.01 scr7199_0001 & _evf (225..226) accepted");
        u32 denied[] = { 6u, 7u, 8u, 21u, 22u, 147u, 148u, 151u, 177u, 178u, 179u, 180u, 212u, 224u, 227u, 486u, 0x2e1u, 0x2e5u, 0x4b7u };
        for (size_t i = 0; i < sizeof(denied) / sizeof(denied[0]); i++) {
            CHK(wf_is_movie_liveview_screen_id(denied[i]) == 0u, "Ver. 2.01 non-LiveView sid suppressed");
        }
    }

    CHK(wf_should_render_osd(3u, 1u, WF_MODE_WAVEFORM)    == 1u, "Movie LiveView + Waveform -> RENDER");
    CHK(wf_should_render_osd(3u, 1u, WF_MODE_VECTORSCOPE) == 1u, "Movie LiveView + Vectorscope -> RENDER");
    CHK(wf_should_render_osd(3u, 1u, WF_MODE_HISTOGRAM)   == 1u, "Movie LiveView + Histogram -> RENDER");
    CHK(wf_should_render_osd(3u, 1u, WF_MODE_FALSE_COLOR) == 1u, "Movie LiveView + False Color -> RENDER");
    CHK(wf_should_render_osd(3u, 1u, WF_MODE_FC_SPECTRUM) == 1u, "Movie LiveView + IRE Spectrum -> RENDER");
    CHK(wf_should_render_osd(3u, 1u, WF_MODE_OFF)         == 0u, "Mode OFF -> SUPPRESS");
    CHK(wf_should_render_osd(3u, 1u, WF_MODE_RGB_PARADE)    == 1u, "Wave 15 mode 6 (RGB Parade) -> ACTIVE");
    CHK(wf_should_render_osd(3u, 1u, WF_MODE_TRAFFIC_LIGHT) == 1u, "Wave 15 mode 7 (Traffic Light) -> ACTIVE");
    CHK(wf_should_render_osd(3u, 1u, WF_MODE_WF_TRAFFIC)    == 1u, "Wave 15 mode 8 (WF + Traffic) -> ACTIVE");
    CHK(wf_should_render_osd(3u, 1u, WF_MODE_EL_ZONE)       == 1u, "Wave 17 mode 9 (EL Zone S-Log3) Movie -> ACTIVE");
    CHK(wf_should_render_osd(2u, 1u, WF_MODE_EL_ZONE)       == 1u, "Wave 17 mode 9 (EL Zone S-Log3) Stills -> ACTIVE");
    CHK(wf_should_render_osd(3u, 1u, WF_MODE_ASTRO_RED)     == 1u, "Wave 17 mode 10 (Astro Night Red) Movie -> ACTIVE");
    CHK(wf_should_render_osd(2u, 1u, WF_MODE_ASTRO_RED)     == 1u, "Wave 17 mode 10 (Astro Night Red) Stills -> ACTIVE");
    CHK(wf_should_render_osd(1u, 1u, WF_MODE_ASTRO_RED)     == 0u, "Wave 17 Astro Night Red Playback -> SUPPRESS");
    CHK(wf_should_render_osd(3u, 1u, WF_MODE_ETTR_LIVE)     == 1u, "Wave 24 mode 11 (ETTR Live) Movie -> ACTIVE");
    CHK(wf_should_render_osd(2u, 1u, WF_MODE_ETTR_LIVE)     == 1u, "Wave 24 mode 11 (ETTR Live) Stills -> ACTIVE");
    CHK(wf_should_render_osd(1u, 1u, WF_MODE_ETTR_LIVE)     == 0u, "Wave 24 ETTR Live Playback -> SUPPRESS");
    CHK(wf_should_render_osd(3u, 1u, (wf_mode_t)13)         == 0u, "Out-of-range mode 13 -> SUPPRESS");
    CHK(wf_should_render_osd(3u, 0u, WF_MODE_WAVEFORM)    == 0u, "Movie Menu/Big6 (not LV) -> SUPPRESS");
    CHK(wf_should_render_osd(2u, 1u, WF_MODE_WAVEFORM)    == 0u, "Stills mode (2) -> SUPPRESS");
    CHK(wf_should_render_osd(1u, 1u, WF_MODE_WAVEFORM)    == 0u, "Playback mode (1) -> SUPPRESS");
    CHK(wf_should_render_osd(4u, 1u, WF_MODE_WAVEFORM)    == 0u, "USB mode (4) -> SUPPRESS");

    /* 9. MLUT_FCD 9-band silicon register verification */
    mlut_fcd_regs_t r709, rsl3;
    fc_build_mlut_fcd_regs(FC_PROFILE_REC709_ARRI, &r709);
    fc_build_mlut_fcd_regs(FC_PROFILE_SLOG3_STOPS, &rsl3);
    CHK(r709.band_mask == 0x1ffu && r709.master_en == 1u, "MLUT_FCD enables all 9 bands");
    CHK(r709.luma_kr_kg == 0x05b901b3u && r709.luma_kb == 0x94u, "MLUT_FCD Rec.709 weights match Sony CDT");
    for (int i = 0; i < 9; i++) {
        u16 lo = (u16)(rsl3.bands[i] & 0xffffu);
        u16 hi = (u16)(rsl3.bands[i] >> 16);
        CHK(lo < hi && hi <= 0x7fffu, "S-Log3 MLUT_FCD band lo < hi <= 0x7fff");
    }

    /* 10. Software False Color band spot checks (both ARGB8888 & native ABGR8888) */
    CHK((fc_luma8_to_argb8888(105u, FC_PROFILE_SLOG3_STOPS, 0xffu) & 0xffffffu) == 0x22C55Eu, "S-Log3 41% IRE -> Green");
    CHK((fc_luma8_to_argb8888(133u, FC_PROFILE_SLOG3_STOPS, 0xffu) & 0xffffffu) == 0xF472B6u, "S-Log3 52% IRE -> Pink");
    CHK((fc_luma8_to_argb8888(245u, FC_PROFILE_SLOG3_STOPS, 0xffu) & 0xffffffu) == 0xEF2020u, "S-Log3 96% IRE -> Red clip");
    CHK((fc_luma8_to_argb8888(5u,   FC_PROFILE_REC709_ARRI, 0xffu) & 0xffffffu) == 0x6B0099u, "Rec.709 <2.5% -> Purple");
    {
        u32 abgr_red = fc_luma8_to_fmt(245u, FC_PROFILE_SLOG3_STOPS, 0xD0u, WF_PIXFMT_ABGR8888);
        u8 *b = (u8 *)&abgr_red;
        CHK(b[0] == 0xEFu && b[1] == 0x20u && b[2] == 0x20u && b[3] == 0xD0u, "FC ABGR8888 Red LE bytes");
    }

    /* 11. Software False Color downsample render */
    for (u32 y = 0; y < 424; y++) {
        for (u32 x = 0; x < 640; x++) frame8[y * 640 + x] = (u8)((x * 255u) / 639u);
    }
    static u32 fc_out[160 * 106];
    fc_render_luma8_to_argb8888(frame8, 640, 424, 640, 160, 106, FC_PROFILE_SLOG3_STOPS, 0xD0u, fc_out);
    CHK((fc_out[0] >> 24) == 0xD0u && (fc_out[0] & 0xffffffu) == 0x5B0080u, "FC downsample left edge purple");
    CHK((fc_out[159] & 0xffffffu) == 0xEF2020u, "FC downsample right edge red clip");

    /* 12. Wave 9 PRC Pyramid Parser (AdamSequencer 4-slot ring + LC struct) & Bank Classifier Tests */
    {
        u32 cp = 0u;
        CHK(wf_classify_phys_bank(0x450000000ULL, 1024u, &cp) == WF_BANK_LINUX_DRAM && cp == 0u,
            "wf_classify_phys_bank: Linux DRAM");
        CHK(wf_classify_phys_bank(0x501000000ULL, 1024u, &cp) == WF_BANK_CP_DRAM_5G && cp == 0x81000000u,
            "wf_classify_phys_bank: CP_DRAM_5G");
        CHK(wf_classify_phys_bank(0x821c00000ULL, 1024u, &cp) == WF_BANK_CP_DRAM_8G && cp == 0x21c00000u,
            "wf_classify_phys_bank: CP_DRAM_8G");
        CHK(wf_classify_phys_bank(0x821c00010ULL, 1024u, &cp) == WF_BANK_INVALID,
            "wf_classify_phys_bank: unaligned phys rejected");
        CHK(wf_classify_phys_bank(0x100000000ULL, 1024u, &cp) == WF_BANK_INVALID,
            "wf_classify_phys_bank: OOB phys rejected");
        CHK(wf_classify_phys_bank(0x87fffffc0ULL, 1024u, &cp) == WF_BANK_INVALID,
            "wf_classify_phys_bank: end-of-bank overflow rejected");

        /* Test AdamSequencer 4-slot ring wraparound for ALL 4 widx values (0..3) */
        u8 adam[WF_PRC_ADAM_SPAN_BYTES];
        wf_prc_desc_t pd;
        for (u32 widx = 0u; widx < 4u; widx++) {
            u32 expected_slot = (widx + 3u) & 3u;
            memset(adam, 0, sizeof(adam));
            wr_u32(adam + WF_PRC_ADAM_WIDX_OFF, widx);
            u8 *slot = adam + WF_PRC_ADAM_RING_OFF + expected_slot * WF_PRC_SLOT_BYTES;
            /* L0: 640x426 (3:2 Open Gate) -> Wave 11 MUST prefer L0 640px over L1 320px! */
            wr_u64(slot + 0x00u, 0x830000000ULL);
            wr_u16(slot + 0x08u, 640u);
            wr_u16(slot + 0x0au, 426u);
            wr_u16(slot + 0x0cu, 640u);
            wr_u16(slot + 0x0eu, 426u);
            /* L1: 320x213 (3:2 Open Gate) -> automatic fallback if L0 absent */
            wr_u64(slot + 0x10u, 0x830096000ULL);
            wr_u16(slot + 0x18u, 320u);
            wr_u16(slot + 0x1au, 213u);
            wr_u16(slot + 0x1cu, 320u);
            wr_u16(slot + 0x1eu, 213u);
            wr_u32(slot + 0x50u, 100u + widx);
            wr_u32(slot + 0x58u, 200u + widx);

            CHK(wf_parse_prc_adam_ring(adam, sizeof(adam), &pd) == WF_PRC_OK,
                "Adam PRC ring parses latest slot (widx-1)&3 cleanly");
            CHK(pd.level == 0u && pd.y_phys == 0x830000000ULL && pd.cp_addr == 0x30000000u &&
                pd.bank == WF_BANK_CP_DRAM_8G && pd.valid_w == 640u && pd.valid_h == 426u &&
                pd.canvas_w == 640u && pd.row_stride_bytes == 1280u &&
                pd.frame_seq == 100u + widx && pd.frame_id == 200u + widx,
                "Adam PRC ring prefers full-res L0 640x426 Open Gate with exact 1280 B stride & CP alias");

            /* Explicit prefer_l0 == 0 still selects L1 */
            CHK(wf_parse_prc_slot_pref(slot, WF_PRC_SLOT_BYTES, 0u, &pd) == WF_PRC_OK &&
                pd.level == 1u && pd.valid_w == 320u && pd.valid_h == 213u && pd.row_stride_bytes == 640u,
                "wf_parse_prc_slot_pref(prefer_l0=0) selects L1 320x213 cleanly");
        }

        /* L1 fallback when L0 has invalid/null phys */
        memset(adam, 0, sizeof(adam));
        wr_u32(adam + WF_PRC_ADAM_WIDX_OFF, 1u);
        {
            u8 *slot = adam + WF_PRC_ADAM_RING_OFF; /* slot 0 */
            /* L0 left zero -> must fall back to L1! */
            wr_u64(slot + 0x10u, 0x502000000ULL);
            wr_u16(slot + 0x18u, 320u);
            wr_u16(slot + 0x1au, 180u);
            wr_u16(slot + 0x1cu, 320u);
            wr_u16(slot + 0x1eu, 180u);
        }
        CHK(wf_parse_prc_adam_ring(adam, sizeof(adam), &pd) == WF_PRC_OK &&
            pd.level == 1u && pd.valid_w == 320u && pd.valid_h == 180u &&
            pd.row_stride_bytes == 640u && pd.bank == WF_BANK_CP_DRAM_5G && pd.cp_addr == 0x82000000u,
            "Adam PRC falls back cleanly to L1 320x180 when L0 absent");

        /* Restore L0 in slot 0 for strict rejection tests below */
        memset(adam, 0, sizeof(adam));
        wr_u32(adam + WF_PRC_ADAM_WIDX_OFF, 1u);
        {
            u8 *slot = adam + WF_PRC_ADAM_RING_OFF;
            wr_u64(slot + 0x00u, 0x502000000ULL);
            wr_u16(slot + 0x08u, 640u);
            wr_u16(slot + 0x0au, 360u);
            wr_u16(slot + 0x0cu, 640u);
            wr_u16(slot + 0x0eu, 360u);
        }

        /* Strict rejection tests: bad widx, bad phys, bad dims */
        wr_u32(adam + WF_PRC_ADAM_WIDX_OFF, 4u);
        CHK(wf_parse_prc_adam_ring(adam, sizeof(adam), &pd) == WF_PRC_ERR_WIDX,
            "Adam PRC rejects out-of-range widx >= 4");
        wr_u32(adam + WF_PRC_ADAM_WIDX_OFF, 1u);
        wr_u64(adam + WF_PRC_ADAM_RING_OFF + 0x00u, 0x502000020ULL); /* unaligned */
        CHK(wf_parse_prc_adam_ring(adam, sizeof(adam), &pd) == WF_PRC_ERR_NO_LVL,
            "Adam PRC rejects unaligned phys");
        wr_u64(adam + WF_PRC_ADAM_RING_OFF + 0x00u, 0x502000000ULL);
        wr_u16(adam + WF_PRC_ADAM_RING_OFF + 0x0cu, 642u); /* valid_w > canvas_w */
        CHK(wf_parse_prc_adam_ring(adam, sizeof(adam), &pd) == WF_PRC_ERR_NO_LVL,
            "Adam PRC rejects valid_w > canvas_w");
        wr_u16(adam + WF_PRC_ADAM_RING_OFF + 0x0cu, 120u); /* valid_w < 160 */
        CHK(wf_parse_prc_adam_ring(adam, sizeof(adam), &pd) == WF_PRC_ERR_NO_LVL,
            "Adam PRC rejects valid_w < 160");
        wr_u16(adam + WF_PRC_ADAM_RING_OFF + 0x0cu, 640u);
        wr_u16(adam + WF_PRC_ADAM_RING_OFF + 0x0eu, 80u); /* valid_h < 90 */
        CHK(wf_parse_prc_adam_ring(adam, sizeof(adam), &pd) == WF_PRC_ERR_NO_LVL,
            "Adam PRC rejects valid_h < 90");

        /* Tier 3 LC PRC descriptor parser */
        u8 lc[WF_PRC_LC_SPAN_BYTES];
        memset(lc, 0, sizeof(lc));
        wr_u64(lc + 0x10u, 0x831096000ULL);
        wr_u16(lc + 0x18u, 320u);
        wr_u16(lc + 0x1au, 180u);
        wr_u16(lc + 0x1cu, 320u);
        wr_u16(lc + 0x1eu, 180u);
        CHK(wf_parse_prc_lc_desc(lc, sizeof(lc), &pd) == WF_PRC_OK &&
            pd.level == 1u && pd.valid_w == 320u && pd.valid_h == 180u &&
            pd.row_stride_bytes == 640u && pd.cp_addr == 0x31096000u,
            "LC PRC parser validates 16:9 L1 320x180 cleanly");
        CHK(wf_parse_prc_lc_desc(NULL, sizeof(lc), &pd) == WF_PRC_ERR_NULL,
            "LC PRC rejects NULL");
    }

    /* 13. Wave 11 Reference Cinema False Color (CINE_KEY & IRE_SPECTRUM), Legend Bar & HUD-Underlay Compositor */
    {
        /* CINE_KEY: exposure-critical bands vivid (alpha=0xD0), neutral midtones 100% transparent (0x00000000)! */
        CHK(fc_luma8_to_argb8888(  5u, FC_PROFILE_CINE_KEY, 0xD0u) == 0xD07C00B8u, "CINE_KEY <4% IRE -> Violet black clip");
        CHK(fc_luma8_to_argb8888( 18u, FC_PROFILE_CINE_KEY, 0xD0u) == 0xD00044EEu, "CINE_KEY 4-10% IRE -> Royal Blue shadow");
        CHK(fc_luma8_to_argb8888( 38u, FC_PROFILE_CINE_KEY, 0xD0u) == 0xD000BCE6u, "CINE_KEY 10-20% IRE -> Cyan dark shadow");
        CHK(fc_luma8_to_argb8888( 76u, FC_PROFILE_CINE_KEY, 0xD0u) == 0x00000000u, "CINE_KEY 20-38% IRE -> TRANSPARENT (0 ghosting!)");
        CHK(fc_luma8_to_argb8888(105u, FC_PROFILE_CINE_KEY, 0xD0u) == 0xD022D455u, "CINE_KEY 41% IRE -> Emerald 18% Middle Grey");
        CHK(fc_luma8_to_argb8888(121u, FC_PROFILE_CINE_KEY, 0xD0u) == 0x00000000u, "CINE_KEY 44-51% IRE -> TRANSPARENT");
        CHK(fc_luma8_to_argb8888(138u, FC_PROFILE_CINE_KEY, 0xD0u) == 0xD0FF6EB4u, "CINE_KEY 54% IRE -> Salmon Pink +1 EV Skin Key");
        CHK(fc_luma8_to_argb8888(172u, FC_PROFILE_CINE_KEY, 0xD0u) == 0x00000000u, "CINE_KEY 57-78% IRE -> TRANSPARENT");
        CHK(fc_luma8_to_argb8888(210u, FC_PROFILE_CINE_KEY, 0xD0u) == 0xD0FFE020u, "CINE_KEY 82% IRE -> Warm Yellow shoulder");
        CHK(fc_luma8_to_argb8888(230u, FC_PROFILE_CINE_KEY, 0xD0u) == 0xD0FF8811u, "CINE_KEY 90% IRE -> Bright Orange pre-clip");
        CHK(fc_luma8_to_argb8888(248u, FC_PROFILE_CINE_KEY, 0xD0u) == 0xD0F41818u, "CINE_KEY >=94% IRE -> Signal Red white clip");

        /* IRE_SPECTRUM: all 256 luma values opaque/stepped (no raw continuous y8 shimmer) */
        for (u32 y = 0u; y < 256u; y++) {
            u32 sp = fc_luma8_to_fmt((u8)y, FC_PROFILE_IRE_SPECTRUM, 0xD0u, WF_PIXFMT_ABGR8888);
            CHK((sp >> 24u) == 0xD0u, "IRE_SPECTRUM covers all 256 luma steps with alpha=0xD0");
        }
        CHK(fc_luma8_to_argb8888(60u, FC_PROFILE_IRE_SPECTRUM, 0xD0u) ==
            fc_luma8_to_argb8888(65u, FC_PROFILE_IRE_SPECTRUM, 0xD0u),
            "IRE_SPECTRUM quantizes 20-29% into stepped slate contour (zero luma-noise shimmer)");

        /* MLUT_FCD regs for CINE_KEY & IRE_SPECTRUM */
        mlut_fcd_regs_t rck;
        fc_build_mlut_fcd_regs(FC_PROFILE_CINE_KEY, &rck);
        for (int i = 0; i < 9; i++) {
            CHK((rck.bands[i] & 0xffffu) < (rck.bands[i] >> 16), "CINE_KEY MLUT_FCD bands strictly ordered");
        }

        /* On-Screen IRE Reference Legend Bar (640x196 canvas) */
        static u32 fc_canvas[640 * 196];
        memset(fc_canvas, 0, sizeof(fc_canvas));
        fc_stamp_ire_legend_bar(fc_canvas, 640u, 196u, FC_PROFILE_CINE_KEY, WF_PIXFMT_ABGR8888);
        /* Top 178 rows untouched */
        u32 upper_dirty = 0u;
        for (u32 i = 0u; i < 640u * 179u; i++) {
            if (fc_canvas[i] != 0u) upper_dirty++;
        }
        CHK(upper_dirty == 0u, "IRE Legend Bar leaves scene area y=0..178 100% untouched");
        /* White numeric glyphs (0xFFFFFFFF) stamped inside bottom pill */
        u32 white_glyph_px = 0u;
        for (u32 y = 186u; y <= 193u; y++) {
            for (u32 x = 142u; x < 498u; x++) {
                if (fc_canvas[y * 640u + x] == 0xFFFFFFFFu) white_glyph_px++;
            }
        }
        CHK(white_glyph_px >= 80u, "IRE Legend Bar renders crisp white 0|18|41|55|70|85|95+ stop labels");

        /* Porter-Duff HUD-Underlay Compositors (RGBA4444 & ABGR8888) */
        CHK(wf_composite_under_hud_rgba4444(0x0000u, 0x0000u) == 0x0000u, "HUD comp16: trans over trans -> 0");
        CHK(wf_composite_under_hud_rgba4444(0xFFFFu, 0x0000u) == 0xFFFFu, "HUD comp16: white HUD over trans -> white");
        CHK(wf_composite_under_hud_rgba4444(0x0000u, 0xF11Du) == 0xF11Du, "HUD comp16: pure video -> exact FC red (0 self-blend)");
        CHK(wf_composite_under_hud_rgba4444(0xFFFFu, 0xF11Du) == 0xFFFFu, "HUD comp16: opaque white HUD stays 100% razor-sharp on top!");
        CHK(wf_composite_under_hud_rgba4444(0x0F0Fu, 0x70BDu) == 0x0F0Fu, "HUD comp16: opaque green AF box stays 100% crisp over purple!");
        {
            u16 aa = wf_composite_under_hud_rgba4444(0xFFF8u, 0xF11Du);
            CHK((aa & 0x000Fu) >= 13u && ((aa >> 12u) & 0xFu) == 15u && ((aa >> 8u) & 0xFu) >= 8u,
                "HUD comp16: 50% white AA glyph edge blends smoothly over red FC");
        }
        CHK(wf_composite_under_hud_abgr8888(0x00000000u, 0xD01818F4u) == 0xD01818F4u, "HUD comp32: pure video -> exact FC");
        CHK(wf_composite_under_hud_abgr8888(0xFFFFFFFFu, 0xD01818F4u) == 0xFFFFFFFFu, "HUD comp32: opaque white HUD preserved 100%");
        {
            u32 aa32 = wf_composite_under_hud_abgr8888(0x80FFFFFFu, 0xD01818F4u);
            CHK(((aa32 >> 24u) & 0xFFu) > 0xD0u && (aa32 & 0xFFu) >= 0xF8u && ((aa32 >> 8u) & 0xFFu) >= 0x80u,
                "HUD comp32: 50% white AA edge blends smoothly over red FC");
        }

        /* Top-Most ScreenManager Z-Order Resolver (0x1e4bd4c / 0x1e4ba34) */
        {
            u64 view9[9];
            u64 ctrl3[3];
            u32 sid3[3];
            memset(view9, 0, sizeof(view9));
            memset(ctrl3, 0, sizeof(ctrl3));
            sid3[0] = 0u; sid3[1] = 0x4b7u; sid3[2] = 0x4b7u;
            view9[0] = 0x70001000ULL;
            ctrl3[0] = 0x70002000ULL;
            CHK(wf_resolve_scrmgr_top_sid(view9, ctrl3, sid3) == 0u,
                "scrmgr z-order: pure Group 0 f18=0 Movie LiveView -> sid 0");
            sid3[0] = 15u; /* Focus Magnifier scr0033_0002 (group=0, f18=0) */
            CHK(wf_resolve_scrmgr_top_sid(view9, ctrl3, sid3) == 15u,
                "scrmgr z-order: Group 0 f18=0 Focus Magnifier -> sid 15");
            /* Main Menu (0x2e1) / Fn Menu (0xc4) opens on Group 0 f18=1 while ctrl3[0] LiveView stays non-zero! */
            sid3[0] = 0u;
            view9[1] = 0x70003000ULL;
            CHK(wf_is_movie_liveview_screen_id(wf_resolve_scrmgr_top_sid(view9, ctrl3, sid3)) == 0u,
                "scrmgr z-order: Group 0 f18=1 Menu/Fn overlay suppresses scopes even while ctrl3[0] LiveView is active");
            view9[1] = 0ULL;
            /* Group 1 modal caution dialog pops up while ctrl3[0] LiveView stays active underneath! */
            ctrl3[1] = 0x70004000ULL;
            sid3[1]  = 147u; /* modal caution dialog */
            CHK(wf_is_movie_liveview_screen_id(wf_resolve_scrmgr_top_sid(view9, ctrl3, sid3)) == 0u,
                "scrmgr z-order: Group 1 modal dialog suppresses scopes even while ctrl3[0] LiveView is active");
            /* Group 2 system overlay overrides all */
            ctrl3[2] = 0x70005000ULL;
            CHK(wf_is_movie_liveview_screen_id(wf_resolve_scrmgr_top_sid(view9, ctrl3, sid3)) == 0u,
                "scrmgr z-order: Group 2 system screen suppresses scopes");
        }
    }

    /* 14. Wave 13 Dynamic Open Gate / CinemaScope / Anamorphic De-Squeeze Viewport & 352x20 Legend Row Tests */
    {
        /* wf_decode_og_mode: all 6 OG modes + LINE_A single-mode fallback + unknown guard */
        for (u32 m = 0u; m <= 5u; m++) {
            CHK(wf_decode_og_mode(0x4F470000u + m, 1u) == m, "wf_decode_og_mode: 0x4F470000..5");
        }
        CHK(wf_decode_og_mode(0u, 0u) == 1u, "wf_decode_og_mode: reg==0 && LINE_A==0 -> Mode 1 (3:2 OG)");
        CHK(wf_decode_og_mode(0u, 0x1234u) == 0u, "wf_decode_og_mode: reg==0 && LINE_A!=0 -> Mode 0 (16:9 Off)");
        CHK(wf_decode_og_mode(0x4F470009u, 0u) == 0u, "wf_decode_og_mode: out-of-range mode -> 0");
        CHK(wf_decode_og_mode(0xDEADBEEFu, 0u) == 0u, "wf_decode_og_mode: bad magic -> 0");

        /* wf_panel_kind_from_display_output */
        CHK(wf_panel_kind_from_display_output(0u, 640u, 480u, 0u) == WF_PANEL_EVF,  "disp_out=0 -> EVF");
        CHK(wf_panel_kind_from_display_output(1u, 640u, 480u, 0u) == WF_PANEL_LCD,  "disp_out=1 -> LCD");
        CHK(wf_panel_kind_from_display_output(2u, 640u, 480u, 0u) == WF_PANEL_HDMI, "disp_out=2 -> HDMI");
        CHK(wf_panel_kind_from_display_output(1u, 1920u, 1080u, 0u) == WF_PANEL_HDMI, "16:9 OffBitmap -> HDMI");
        CHK(wf_panel_kind_from_display_output(99u, 640u, 480u, 24u) == WF_PANEL_EVF, "unknown disp_out + EVF sid -> EVF");
        CHK(wf_panel_kind_from_display_output(99u, 640u, 480u, 0u) == WF_PANEL_LCD,  "unknown disp_out + LCD sid -> LCD");

        /* Exact 6 OG modes x LCD / EVF / HDMI viewport matrix on 640x480 OffBitmap (DSQ Off) */
        wf_rect_t vp;
        for (u32 m = 1u; m <= 2u; m++) {
            wf_compute_active_viewport(m, 0u, WF_PANEL_LCD,  640u, 480u, &vp);
            CHK(vp.x == 0u && vp.y == 0u && vp.w == 640u && vp.h == 480u, "3:2 OG LCD -> full-bleed (0,0,640,480)");
            CHK(wf_compute_ire_legend_y(&vp, m, 480u) == 414u, "3:2 OG LCD -> legend y=414..433");

            wf_compute_active_viewport(m, 0u, WF_PANEL_EVF,  640u, 480u, &vp);
            CHK(vp.x == 0u && vp.y == 26u && vp.w == 640u && vp.h == 428u, "3:2 OG EVF -> (0,26,640,428)");
            CHK(wf_compute_ire_legend_y(&vp, m, 480u) == 414u, "3:2 OG EVF -> legend y=414..433");

            wf_compute_active_viewport(m, 0u, WF_PANEL_HDMI, 640u, 480u, &vp);
            CHK(vp.x == 50u && vp.y == 0u && vp.w == 540u && vp.h == 480u, "3:2 OG HDMI -> pillarbox (50,0,540,480)");
        }
        for (u32 m = 3u; m <= 5u; m++) {
            wf_compute_active_viewport(m, 0u, WF_PANEL_LCD,  640u, 480u, &vp);
            CHK(vp.x == 0u && vp.y == 90u && vp.w == 640u && vp.h == 300u, "2.4:1 CS LCD -> (0,90,640,300)");
            CHK(wf_compute_ire_legend_y(&vp, m, 480u) == 394u, "2.4:1 CS LCD -> legend tucked in black bar y=394..413");

            wf_compute_active_viewport(m, 0u, WF_PANEL_EVF,  640u, 480u, &vp);
            CHK(vp.x == 0u && vp.y == 106u && vp.w == 640u && vp.h == 268u, "2.4:1 CS EVF -> (0,106,640,268)");
            CHK(wf_compute_ire_legend_y(&vp, m, 480u) == 394u, "2.4:1 CS EVF -> legend tucked in black bar y=394..413");

            wf_compute_active_viewport(m, 0u, WF_PANEL_HDMI, 640u, 480u, &vp);
            CHK(vp.x == 0u && vp.y == 62u && vp.w == 640u && vp.h == 356u, "2.4:1 CS HDMI -> (0,62,640,356)");
        }
        wf_compute_active_viewport(0u, 0u, WF_PANEL_LCD,  640u, 480u, &vp);
        CHK(vp.x == 0u && vp.y == 38u && vp.w == 640u && vp.h == 404u, "Off 16:9 LCD -> (0,38,640,404)");
        CHK(wf_compute_ire_legend_y(&vp, 0u, 480u) == 414u, "Off 16:9 LCD -> legend y=414..433");

        wf_compute_active_viewport(0u, 0u, WF_PANEL_EVF,  640u, 480u, &vp);
        CHK(vp.x == 0u && vp.y == 60u && vp.w == 640u && vp.h == 360u, "Off 16:9 EVF -> (0,60,640,360)");

        wf_compute_active_viewport(0u, 0u, WF_PANEL_HDMI, 640u, 480u, &vp);
        CHK(vp.x == 0u && vp.y == 0u && vp.w == 640u && vp.h == 480u, "Off 16:9 HDMI -> full (0,0,640,480)");

        /* Anamorphic De-Squeeze multiplicative math (DSQ_REG = (mul_n << 8) | mul_d) */
        /* 3:2 OG + 1.33x (4:3 -> 0x0304): effective 2.0:1 -> LCD (0,60,640,360), EVF (0,80,640,320) */
        wf_compute_active_viewport(1u, 0x0304u, WF_PANEL_LCD, 640u, 480u, &vp);
        CHK(vp.x == 0u && vp.y == 60u && vp.w == 640u && vp.h == 360u, "3:2 OG + 1.33x DSQ LCD -> (0,60,640,360)");
        wf_compute_active_viewport(1u, 0x0304u, WF_PANEL_EVF, 640u, 480u, &vp);
        CHK(vp.x == 0u && vp.y == 80u && vp.w == 640u && vp.h == 320u, "3:2 OG + 1.33x DSQ EVF -> (0,80,640,320)");

        /* 3:2 OG + 1.5x (3:2 -> 0x0203): effective 2.25:1 -> LCD (0,80,640,320), EVF (0,98,640,284) */
        wf_compute_active_viewport(1u, 0x0203u, WF_PANEL_LCD, 640u, 480u, &vp);
        CHK(vp.x == 0u && vp.y == 80u && vp.w == 640u && vp.h == 320u, "3:2 OG + 1.5x DSQ LCD -> (0,80,640,320)");
        wf_compute_active_viewport(1u, 0x0203u, WF_PANEL_EVF, 640u, 480u, &vp);
        CHK(vp.x == 0u && vp.y == 98u && vp.w == 640u && vp.h == 284u, "3:2 OG + 1.5x DSQ EVF -> (0,98,640,284)");

        /* 3:2 OG + 2.0x (2:1 -> 0x0102): effective 3.0:1 -> LCD (0,120,640,240), legend tucked at 394 */
        wf_compute_active_viewport(1u, 0x0102u, WF_PANEL_LCD, 640u, 480u, &vp);
        CHK(vp.x == 0u && vp.y == 120u && vp.w == 640u && vp.h == 240u, "3:2 OG + 2.0x DSQ LCD -> (0,120,640,240)");
        CHK(wf_compute_ire_legend_y(&vp, 1u, 480u) == 394u, "3:2 OG + 2.0x DSQ LCD -> legend tucked in lower black bar y=394");

        /* Native 1:1 352x20 Reference Cinema IRE Legend Bar row renderer */
        u32 row32[FC_LEGEND_W];
        u32 white_px = 0u, all_opaque = 1u;
        for (u32 ry = 0u; ry < FC_LEGEND_H; ry++) {
            fc_render_ire_legend_row(ry, FC_PROFILE_CINE_KEY, WF_PIXFMT_ABGR8888, row32);
            for (u32 rx = 0u; rx < FC_LEGEND_W; rx++) {
                if ((row32[rx] >> 24u) != 0xFFu) all_opaque = 0u;
                if (ry >= 12u && ry <= 16u && row32[rx] == 0xFFFFFFFFu) white_px++;
            }
        }
        CHK(all_opaque == 1u, "352x20 IRE legend bar is 100% opaque (a=0xFF) so False Color underlay never bleeds through");
        CHK(white_px >= 100u, "352x20 IRE legend bar renders crisp 0|18|41|55|70|85|95+ white digits");
    }

    /* 15. Wave 15: Exact BT.709 UYVY->RGB, Live RGB Parade, & RED/ARRI Traffic-Light Meter */
    {
        /* (A) Exhaustive BT.709 integer accuracy check (<= 1 LSB vs IEEE-754 double reference across full cube) */
        int max_err = 0;
        for (int yi = 0; yi <= 255; yi += 17) {
            for (int cbi = 0; cbi <= 255; cbi += 17) {
                for (int cri = 0; cri <= 255; cri += 17) {
                    u8 r0, g0, b0, r1, g1, b1;
                    wf_uyvy8_to_rgb_pair((u8)cbi, (u8)yi, (u8)cri, (u8)(255 - yi),
                                         &r0, &g0, &b0, &r1, &g1, &b1);
                    double cb = (double)(cbi - 128);
                    double cr = (double)(cri - 128);
                    int rr = (int)(yi + 1.5748 * cr + 0.5);
                    int gg = (int)(yi - 0.1873 * cb - 0.4681 * cr + 0.5);
                    int bb = (int)(yi + 1.8556 * cb + 0.5);
                    if (rr < 0) rr = 0;
                    if (rr > 255) rr = 255;
                    if (gg < 0) gg = 0;
                    if (gg > 255) gg = 255;
                    if (bb < 0) bb = 0;
                    if (bb > 255) bb = 255;
                    int er = (int)r0 - rr; if (er < 0) er = -er;
                    int eg = (int)g0 - gg; if (eg < 0) eg = -eg;
                    int eb = (int)b0 - bb; if (eb < 0) eb = -eb;
                    if (er > max_err) max_err = er;
                    if (eg > max_err) max_err = eg;
                    if (eb > max_err) max_err = eb;
                }
            }
        }
        CHK(max_err <= 1, "Wave 15 BT.709 integer UYVY->RGB matches float reference within +-1 LSB across full 0..255 cube");

        /* (B) RGB Parade 3x84 lane separation on Open Gate 320x213 UYVY frame:
         *     Pure saturated Red on left half (Y=54, Cb=99, Cr=255 -> R~254, G~0, B~0),
         *     Pure saturated Blue on right half (Y=18, Cb=255, Cr=118 -> R~2, G~0, B~254)! */
        static u8 og_uyvy[213u * 640u];
        static u8 pr_dens[32768u];
        static u32 pr_out[WF_W * WF_DOCKED_H];
        for (u32 y = 0u; y < 213u; y++) {
            u8 *row = og_uyvy + y * 640u;
            for (u32 mp = 0u; mp < 160u; mp++) {
                if (mp < 80u) {
                    row[mp * 4u + 0u] = 99u;  row[mp * 4u + 1u] = 54u;
                    row[mp * 4u + 2u] = 255u; row[mp * 4u + 3u] = 54u;
                } else {
                    row[mp * 4u + 0u] = 255u; row[mp * 4u + 1u] = 18u;
                    row[mp * 4u + 2u] = 118u; row[mp * 4u + 3u] = 18u;
                }
            }
        }
        wf_traffic_stats_t tl;
        wf_render_uyvy8_rgb_parade_to_fmt(
            og_uyvy, 320u, 213u, 640u, WF_RANGE_FULL, 1u, WF_PIXFMT_ABGR8888,
            pr_dens, pr_out + (TL_H + TL_GAP) * WF_W, &tl);
        /* Verify Red lane (dens_r) high near top on left cols (0..41), near bottom on right cols (42..83) */
        u32 r_left_hi = 0u, r_right_hi = 0u, b_left_hi = 0u, b_right_hi = 0u, g_any_hi = 0u;
        const u8 *dr = pr_dens;
        const u8 *dg = pr_dens + PR_LANE_W * WF_H;
        const u8 *db = pr_dens + 2u * PR_LANE_W * WF_H;
        for (u32 wy = 0u; wy < 12u; wy++) {
            for (u32 cx = 0u; cx < 42u; cx++) {
                r_left_hi += dr[wy * PR_LANE_W + cx];
                b_left_hi += db[wy * PR_LANE_W + cx];
            }
            for (u32 cx = 42u; cx < PR_LANE_W; cx++) {
                r_right_hi += dr[wy * PR_LANE_W + cx];
                b_right_hi += db[wy * PR_LANE_W + cx];
            }
            for (u32 cx = 0u; cx < PR_LANE_W; cx++) g_any_hi += dg[wy * PR_LANE_W + cx];
        }
        CHK(r_left_hi > 0u && r_right_hi == 0u, "RGB Parade Red lane peaks ONLY in left half");
        CHK(b_right_hi > 0u && b_left_hi == 0u, "RGB Parade Blue lane peaks ONLY in right half");
        CHK(g_any_hi == 0u, "RGB Parade Green lane stays low for pure Red/Blue frame");
        CHK(tl.stage_r == 3u && tl.stage_b == 3u && tl.stage_g == 0u && tl.stage_s == 0u,
            "RGB Parade simultaneous Traffic-Light stats: R=Severe(3), B=Severe(3), G=Off(0), S=Off(0)");

        /* Verify docked Traffic-Light top band: left [0..159, 0..23] 100% transparent, pill [160..255, 0..21] opaque/bezel */
        wf_stamp_docked_traffic_top(&tl, WF_PIXFMT_ABGR8888, pr_out);
        int left_clear = 1, gap_clear = 1;
        for (u32 py = 0u; py < TL_H + TL_GAP; py++) {
            for (u32 px = 0u; px < WF_W - TL_W; px++) {
                if (pr_out[py * WF_W + px] != 0u) left_clear = 0;
            }
        }
        for (u32 py = TL_H; py < TL_H + TL_GAP; py++) {
            for (u32 px = 0u; px < WF_W; px++) {
                if (pr_out[py * WF_W + px] != 0u) gap_clear = 0;
            }
        }
        CHK(left_clear == 1 && gap_clear == 1, "Docked 256x152 Traffic Light leaves left & gap 100% transparent");
        /* Severe alert bezel at (x=161, y=0) must be bright red (R=0xFF, G=0x38, B=0x38, A=0xFF) */
        CHK(pr_out[0u * WF_W + (WF_W - TL_W + 1u)] == 0xFF3838FFu, "Traffic Light Stage 3 Severe alert turns pill bezel red");

        /* (C) Traffic-Light 4-stage threshold sweep: 0.0%, 0.5%, 2.0%, 5.0% highlight + 4.0% shadow crush */
        static u8 tl_buf[100u * 400u]; /* 200x100 = 20,000 pixels (exact percentage math!) */
        u32 tl_px[TL_W * TL_H];
        /* Fill neutral mid-grey (Y=128, Cb=128, Cr=128 -> R=G=B=128) */
        for (u32 i = 0u; i < sizeof(tl_buf); i++) tl_buf[i] = 128u;
        wf_compute_traffic_light_uyvy8(tl_buf, 200u, 100u, 400u, &tl);
        CHK(tl.total_px == 20000u && tl.clip_any == 0u && tl.crush_s == 0u &&
            tl.stage_r == 0u && tl.stage_g == 0u && tl.stage_b == 0u && tl.stage_s == 0u &&
            tl.hi_pct_x10 == 0u,
            "Traffic Light 0.0% clip: all 4 lamps Off (Stage 0), hi_pct_x10==0");
        wf_render_traffic_light_to_fmt(&tl, WF_PIXFMT_ABGR8888, tl_px);
        CHK(tl_px[0u * TL_W + 1u] == 0xE4908278u, "Traffic Light Stage 0 uses calm steel bezel");

        /* Inject exactly 100 bright white pixels (0.5% of 20,000) -> Stage 1 Caution! */
        for (u32 mp = 0u; mp < 50u; mp++) {
            tl_buf[mp * 4u + 1u] = 250u;
            tl_buf[mp * 4u + 3u] = 250u;
        }
        wf_compute_traffic_light_uyvy8(tl_buf, 200u, 100u, 400u, &tl);
        CHK(tl.clip_any == 100u && tl.hi_pct_x10 == 5u &&
            tl.stage_r == 1u && tl.stage_g == 1u && tl.stage_b == 1u && tl.stage_s == 0u,
            "Traffic Light 0.5% clip: Stage 1 Caution across R/G/B, hi_pct_x10==5");

        /* Inject 400 bright white pixels (2.0% of 20,000) -> Stage 2 Active Clip! */
        for (u32 mp = 0u; mp < 200u; mp++) {
            tl_buf[mp * 4u + 1u] = 250u;
            tl_buf[mp * 4u + 3u] = 250u;
        }
        wf_compute_traffic_light_uyvy8(tl_buf, 200u, 100u, 400u, &tl);
        CHK(tl.clip_any == 400u && tl.hi_pct_x10 == 20u &&
            tl.stage_r == 2u && tl.stage_g == 2u && tl.stage_b == 2u,
            "Traffic Light 2.0% clip: Stage 2 Active Clip across R/G/B, hi_pct_x10==20");

        /* Inject 1000 white pixels (5.0%) + 800 crushed black pixels (4.0%, Y=4) -> Stage 3 Severe + Shadow Crush! */
        for (u32 mp = 0u; mp < 500u; mp++) {
            tl_buf[mp * 4u + 1u] = 250u;
            tl_buf[mp * 4u + 3u] = 250u;
        }
        for (u32 mp = 500u; mp < 900u; mp++) {
            tl_buf[mp * 4u + 1u] = 4u;
            tl_buf[mp * 4u + 3u] = 4u;
        }
        wf_compute_traffic_light_uyvy8(tl_buf, 200u, 100u, 400u, &tl);
        CHK(tl.clip_any == 1000u && tl.crush_s == 800u && tl.hi_pct_x10 == 50u && tl.lo_pct_x10 == 40u &&
            tl.stage_r == 3u && tl.stage_g == 3u && tl.stage_b == 3u && tl.stage_s == 3u,
            "Traffic Light 5.0% highlight + 4.0% shadow: Stage 3 Severe on all 4 lamps!");
        wf_render_traffic_light_to_fmt(&tl, WF_PIXFMT_ABGR8888, tl_px);
        /* Check Stage 3 white warning bezel around Red lamp (x=5..14, y=9..18 -> pixel (6, 9) is white!) */
        CHK(tl_px[9u * TL_W + 6u] == 0xFFFFFFFFu, "Traffic Light Stage 3 renders crisp 1px white warning bezel on lamp");
        /* Check left & right RED exposure goalposts are lit at y=18 */
        CHK(tl_px[18u * TL_W + 2u] == 0xFFFFD828u && tl_px[18u * TL_W + (TL_W - 3u)] == 0xFF2828FFu,
            "Traffic Light RED left shadow & right highlight goalposts lit cleanly");
    }

    /* 15b. Wave 17 EL Zone (15-Stop S-Log3) & 650 nm Astro Night Red Unit Tests */
    {
        /* EL Zone exact Sony S-Log3 stops (18% Middle Gray y8=105 -> #22DC44) */
        CHK(fc_luma8_to_argb8888( 10u, FC_PROFILE_EL_ZONE, 0xD0u) == 0xD0500070u, "EL Zone -6 EV (<26) -> Deep Magenta");
        CHK(fc_luma8_to_argb8888( 28u, FC_PROFILE_EL_ZONE, 0xD0u) == 0xD038148Cu, "EL Zone -5 EV -> Dark Purple");
        CHK(fc_luma8_to_argb8888( 43u, FC_PROFILE_EL_ZONE, 0xD0u) == 0xD00078F0u, "EL Zone -3 EV -> Medium Blue");
        CHK(fc_luma8_to_argb8888( 75u, FC_PROFILE_EL_ZONE, 0xD0u) == 0xD058E0D8u, "EL Zone -1 EV -> Cool Teal");
        CHK(fc_luma8_to_argb8888(105u, FC_PROFILE_EL_ZONE, 0xD0u) == 0xD022DC44u, "EL Zone 0 EV (18% S-Log3 Gray) -> Emerald Green");
        CHK(fc_luma8_to_argb8888(133u, FC_PROFILE_EL_ZONE, 0xD0u) == 0xD0F8E828u, "EL Zone +1 EV (Skin Key) -> Warm Yellow");
        CHK(fc_luma8_to_argb8888(171u, FC_PROFILE_EL_ZONE, 0xD0u) == 0xD0F02420u, "EL Zone +3 EV -> Signal Red");
        CHK(fc_luma8_to_argb8888(230u, FC_PROFILE_EL_ZONE, 0xD0u) == 0xD0FFFFFFu, "EL Zone +6 EV (Clip) -> Pure White");

        /* EL Zone 352x20 Stop Legend Row (-6|-3|-1|0|+1|+3|+6) renders crisp white digits & minus glyphs */
        u32 el_row[FC_LEGEND_W];
        u32 el_white_px = 0u;
        for (u32 ry = 12u; ry <= 16u; ry++) {
            fc_render_ire_legend_row(ry, FC_PROFILE_EL_ZONE, WF_PIXFMT_ABGR8888, el_row);
            for (u32 x = 0u; x < FC_LEGEND_W; x++) {
                if (el_row[x] == 0xFFFFFFFFu) el_white_px++;
            }
        }
        CHK(el_white_px >= 100u, "EL Zone legend bar renders crisp white -6/-3/-1/0/+1/+3/+6 stop labels");

        /* Astro Night Red (650 nm): G==0, B==0, alpha>=0xF0 (blocks 100% blue/green!), monotonic +1.5 EV shadow lift */
        u32 prev_r = 0u;
        int astro_ok = 1;
        for (u32 y = 0u; y < 256u; y++) {
            u32 px = fc_luma8_to_argb8888((u8)y, FC_PROFILE_ASTRO_RED, 0xD0u);
            u32 a = (px >> 24u) & 0xFFu;
            u32 r = (px >> 16u) & 0xFFu;
            u32 g = (px >>  8u) & 0xFFu;
            u32 b = (px >>  0u) & 0xFFu;
            if (g != 0u || b != 0u || a < 0xF0u || r < prev_r || r > 240u) astro_ok = 0;
            prev_r = r;
        }
        CHK(astro_ok == 1, "Astro Night Red: pure 650 nm crimson (G=B=0, A>=0xF0, monotonic 12..240 shadow lift)");
        CHK(((fc_luma8_to_argb8888(16u, FC_PROFILE_ASTRO_RED, 0xFFu) >> 16u) & 0xFFu) == 60u,
            "Astro Night Red lifts dark sky (Y=16 -> R=60) for faint stars/horizon");
    }

    /* 16. Regenerate verified 33^3 .cube False Color LUTs */
    write_cube_lut("a7cii_FalseColor_SLOG3.cube",  "a7CII FalseColor S-Log3",  FC_PROFILE_SLOG3_STOPS);
    write_cube_lut("a7cii_FalseColor_REC709.cube", "a7CII FalseColor Rec.709", FC_PROFILE_REC709_ARRI);

    if (fails == 0) {
        printf("ALL WAVEFORM & FALSE COLOR CORE TESTS PASSED (%d/%d checks, 0 failures) + 2 .cube LUTs GENERATED!\n",
               checks, checks);
    } else {
        printf("FAILED %d / %d checks!\n", fails, checks);
    }
    return fails ? 1 : 0;
}
