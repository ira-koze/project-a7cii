/*
 * test_raw_video_v1.c -- Host x86_64 + WSL2 QEMU AArch64 NEON Verification Suite
 *
 * Tests Wave 34 Path A (Continuous 24p Internal Bayer RAW Video) core logic:
 *   1. ABI struct sizes, offsets, Ver. 2.01 stride table & IEEE 802.3 CRC-32
 *   2. 12-bit packed Bayer pack/unpack (NEON vs scalar bit-exact parity)
 *   3. Pure-integer ITU-T T.81 SOF3 12-bit 2-component Bayer LJ92 codec:
 *      - Bit-exact byte-for-byte parity between NEON and scalar encoders
 *      - Lossless round-trip (0 max pixel error across 6 Bayer stress patterns)
 *      - Compression ratio check on natural gradients & OOB capacity canary
 *   4. NEON Bayer diagnostic stats parity (min, max, nonzero, mean)
 *   5. Lock-free 8-slot ring buffer backpressure & u32 wrap-around safety
 *   6. Strict 0-NAND Fsys SD drive validation & filename formatting
 *   7. MLV v2.0 block framing (MLVI, RAWI, WAVI, INFO, RTCI, EXPO, LENS, VIDF)
 *      + optional `--emit-mlv-dir <dir>` fixture writer for Python CinemaDNG tests
 */
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>
#include <stddef.h>

#include "../src/raw_video_core.h"
#include "../src/raw_video_neon.c"

static int g_pass = 0;
static int g_fail = 0;

#define CHECK(cond, msg) do { \
    if (cond) { g_pass++; } \
    else { \
        fprintf(stderr, "FAIL [L%d]: %s\n", __LINE__, (msg)); \
        g_fail++; \
    } \
} while (0)

static rv_u32 lcg_next(rv_u32 *st) {
    *st = (*st) * 1664525u + 1013904223u;
    return *st;
}

static void fill_pattern(rv_u16 *img, rv_u32 w, rv_u32 h, int kind) {
    rv_u32 rng = 0x13579BDFu ^ (w * 31u + h * 17u + (rv_u32)kind * 101u);
    for (rv_u32 y = 0u; y < h; ++y) {
        for (rv_u32 x = 0u; x < w; ++x) {
            rv_u16 v = 0u;
            rv_u32 idx = y * w + x;
            if (kind == 0) {
                /* Natural smooth Bayer gradient + subtle RGGB channel offset + mild photon shot noise */
                rv_u32 base = 512u + ((x * 2400u) / (w > 1u ? w - 1u : 1u)) + ((y * 700u) / (h > 1u ? h - 1u : 1u));
                rv_u32 ch = ((y & 1u) << 1) | (x & 1u);
                rv_u32 ch_off = (ch == 0u) ? 90u : (ch == 3u) ? 45u : 180u;
                rv_i32 jitter = (rv_i32)(lcg_next(&rng) >> 29) - 4;
                rv_i32 px = (rv_i32)(base + ch_off) + jitter;
                if (px < 0) px = 0;
                if (px > 4095) px = 4095;
                v = (rv_u16)px;
            } else if (kind == 1) {
                /* High-contrast RGGB checkerboard with sharp tile edges */
                rv_u32 tile = ((x >> 3) ^ (y >> 3)) & 1u;
                rv_u32 ch = ((y & 1u) << 1) | (x & 1u);
                v = tile ? (rv_u16)(3200u + ch * 200u) : (rv_u16)(512u + ch * 80u);
            } else if (kind == 2) {
                /* High-ISO uniform 12-bit noise */
                v = (rv_u16)((lcg_next(&rng) >> 20) & 0x0FFFu);
            } else if (kind == 3) {
                /* Extreme 0 / 4095 alternating delta stress (forces ssss=12 and 0xFF00 byte stuffing) */
                v = (((x >> 1) + y) & 1u) ? 4095u : 0u;
            } else if (kind == 4) {
                /* Flat dark frame (512 optical black level) */
                v = 512u;
            } else {
                /* Ramp hitting 0xFF byte patterns in bitstream */
                v = (rv_u16)(((x * 13u + y * 29u) ^ (x & 1u ? 0x0AA5u : 0x055Au)) & 0x0FFFu);
            }
            img[idx] = v;
        }
    }
}

static void test_abi_and_stride(void) {
    CHECK(sizeof(struct rawv_cp_mbox) == 128u, "rawv_cp_mbox == 128 B");
    CHECK(sizeof(struct rawv_pcidma_req) == 24u, "rawv_pcidma_req == 24 B");
    CHECK(offsetof(struct rawv_cp_mbox, mode) == 0x08u, "mbox.mode at +0x08");
    CHECK(offsetof(struct rawv_cp_mbox, rd_seq) == 0x1Cu, "mbox.rd_seq at +0x1C");
    CHECK(offsetof(struct rawv_cp_mbox, wr_seq) == 0x40u, "mbox.wr_seq at +0x40");
    CHECK(offsetof(struct rawv_cp_mbox, crc32) == 0x68u, "mbox.crc32 at +0x68");

    CHECK(rawv_line_stride(2334u, RAWV_ENC_12B_PACKED) == 3504u, "2334 12b stride == 3504");
    CHECK(rawv_line_stride(2334u, RAWV_ENC_16B_UNCOMP) == 4668u, "2334 16b stride == 4668");
    CHECK(rawv_line_stride(3504u, RAWV_ENC_12B_PACKED) == 5256u, "3504 12b stride == 5256");
    CHECK(rawv_line_stride(3504u, RAWV_ENC_16B_UNCOMP) == 7008u, "3504 16b stride == 7008");
    CHECK(rawv_frame_bytes(2334u, 1558u, RAWV_ENC_12B_PACKED) == 3504u * 1558u, "2.3K OG 12b bytes");
    CHECK(rawv_frame_bytes(2334u, 1314u, RAWV_ENC_12B_PACKED) == 3504u * 1314u, "2.3K 16:9 12b bytes");
    CHECK(rawv_frame_bytes(3504u, 1972u, RAWV_ENC_12B_PACKED) == 5256u * 1972u, "3.5K 16:9 12b bytes");

    /* Mode slot counts & strides (all <= 48 MiB, auto-scaling cleanly down to 24 MiB inside 27 MiB 0x02ac!) */
    CHECK(rawv_slot_count_for_mode(RAWV_MODE_PROBE_1F) == 1u, "PROBE_1F uses 1 slot");
    CHECK(rawv_slot_stride_for_mode(RAWV_MODE_PROBE_1F) == 64u * 1024u * 1024u, "PROBE_1F uses 64 MiB stride");
    CHECK(rawv_slot_count_for_mode(RAWV_MODE_23K_OG_24P) == 8u, "2.3K OG uses 8 slots");
    CHECK(rawv_slot_stride_for_mode(RAWV_MODE_23K_OG_24P) == 8u * 1024u * 1024u, "2.3K OG uses 8 MiB stride");
    CHECK(rawv_slot_count_for_mode(RAWV_MODE_35K_LJ92_24P) == 4u, "3.5K LJ92 uses 4 slots");
    CHECK(rawv_slot_stride_for_mode(RAWV_MODE_35K_LJ92_24P) == 16u * 1024u * 1024u, "3.5K LJ92 uses 16 MiB stride");

    /* Exact IEEE 802.3 CRC-32 cross-check matching ARMv7-R Oracle & Python zlib.crc32 */
    rv_u32 crc_probe = rawv_mbox_desc_crc32(2334u, 1314u, 16u, 4668u, 0x80000000u, 1u);
    CHECK(crc_probe == 0xc32c36dau, "rawv_mbox_desc_crc32 matches IEEE 802.3 zlib 0xc32c36da");
}

static void test_pack12_unpack12(void) {
    static const rv_u32 widths[] = { 2u, 4u, 14u, 16u, 18u, 30u, 32u, 64u, 2334u, 3504u };
    rv_u32 rng = 0xCAFEBABEu;
    for (size_t wi = 0; wi < sizeof(widths) / sizeof(widths[0]); ++wi) {
        rv_u32 w = widths[wi];
        rv_u32 packed_sz = rawv_line_stride(w, RAWV_ENC_12B_PACKED);
        rv_u16 *src   = (rv_u16 *)calloc(w, sizeof(rv_u16));
        rv_u16 *out_s = (rv_u16 *)calloc(w, sizeof(rv_u16));
        rv_u16 *out_n = (rv_u16 *)calloc(w, sizeof(rv_u16));
        rv_u8  *pk    = (rv_u8  *)calloc(packed_sz + 16u, 1u);
        CHECK(src && out_s && out_n && pk, "alloc pack12 test buffers");
        for (rv_u32 i = 0u; i < w; ++i) {
            if (i < 8u) {
                static const rv_u16 edge[8] = { 0u, 1u, 511u, 512u, 2047u, 2048u, 4094u, 4095u };
                src[i] = edge[i];
            } else {
                src[i] = (rv_u16)((lcg_next(&rng) >> 20) & 0x0FFFu);
            }
        }
        rv_u32 nb = rawv_pack12_line_scalar(src, pk, w);
        CHECK(nb == rawv_line_stride(w, RAWV_ENC_12B_PACKED), "pack12 byte count == hardware 16px-aligned stride");
        rv_u32 ns = rawv_unpack12_line_scalar(pk, out_s, w);
        rv_u32 nn = rawv_unpack12_line_neon(pk, out_n, w);
        CHECK(ns == w && nn == w, "unpack12 pixel count");
        CHECK(memcmp(src, out_s, w * sizeof(rv_u16)) == 0, "pack12->unpack12 scalar round-trip");
        CHECK(memcmp(out_s, out_n, w * sizeof(rv_u16)) == 0, "unpack12 NEON bit-exact vs scalar");
        free(src); free(out_s); free(out_n); free(pk);
    }
}

static void test_lj92_codec(void) {
    struct { rv_u32 w; rv_u32 h; int kind; const char *name; } cases[] = {
        { 64u,   48u, 0, "64x48 smooth gradient" },
        { 320u, 180u, 0, "320x180 natural Bayer gradient" },
        { 128u,  96u, 1, "128x96 RGGB checkerboard" },
        { 96u,   64u, 2, "96x64 high-ISO noise" },
        { 64u,   32u, 3, "64x32 extreme 0/4095 stress" },
        { 64u,   32u, 4, "64x32 flat optical black" },
        { 94u,   30u, 5, "94x30 odd-pair ramp (w/2=47)" },
        { 2334u, 16u, 0, "2334x16 Open Gate width slice (w/2=1167)" },
        { 3504u, 16u, 0, "3504x16 3.5K width slice (w/2=1752)" },
    };

    for (size_t ci = 0; ci < sizeof(cases) / sizeof(cases[0]); ++ci) {
        rv_u32 w = cases[ci].w, h = cases[ci].h;
        rv_u32 n_px = w * h;
        rv_u32 cap = n_px * 4u + 4096u;
        rv_u16 *orig = (rv_u16 *)malloc(n_px * sizeof(rv_u16));
        rv_u16 *dec  = (rv_u16 *)calloc(n_px, sizeof(rv_u16));
        rv_u8  *bs_s = (rv_u8  *)malloc(cap);
        rv_u8  *bs_n = (rv_u8  *)malloc(cap);
        CHECK(orig && dec && bs_s && bs_n, "alloc LJ92 buffers");

        fill_pattern(orig, w, h, cases[ci].kind);
        rv_u32 sz_s = rawv_lj92_encode_scalar(orig, w, h, bs_s, cap);
        rv_u32 sz_n = rawv_lj92_encode_neon(orig, w, h, bs_n, cap);

        CHECK(sz_s > 64u && sz_n > 64u, cases[ci].name);
        CHECK(sz_s == sz_n, "LJ92 NEON size == scalar size");
        CHECK(sz_s == sz_n && memcmp(bs_s, bs_n, sz_s) == 0, "LJ92 NEON bytes bit-exact vs scalar");

        /* Verify JPEG SOI (FF D8) and EOI (FF D9) markers */
        CHECK(bs_n[0] == 0xFFu && bs_n[1] == 0xD8u, "LJ92 SOI marker FF D8");
        CHECK(sz_n >= 2u && bs_n[sz_n - 2u] == 0xFFu && bs_n[sz_n - 1u] == 0xD9u, "LJ92 EOI marker FF D9");

        rv_u32 dw = 0u, dh = 0u;
        int ok = rawv_lj92_decode_scalar(bs_n, sz_n, dec, &dw, &dh, n_px);
        CHECK(ok == 1, "LJ92 decode ok");
        CHECK(dw == w && dh == h, "LJ92 decoded dimensions exact");
        CHECK(memcmp(orig, dec, n_px * sizeof(rv_u16)) == 0, "LJ92 lossless 0 max pixel error");

        if (cases[ci].kind == 0 && w >= 320u) {
            rv_u32 packed_bytes = rawv_frame_bytes(w, h, RAWV_ENC_12B_PACKED);
            double ratio = (double)sz_n / (double)packed_bytes;
            printf("  [LJ92] %-42s raw12=%u B -> lj92=%u B (ratio=%.3f)\n",
                   cases[ci].name, packed_bytes, sz_n, ratio);
            CHECK(ratio < 0.70, "LJ92 natural gradient compression < 0.70x vs 12b packed");
        }
        free(orig); free(dec); free(bs_s); free(bs_n);
    }

    /* Capacity overflow guard + canary check (must return 0 without writing past cap) */
    rv_u16 small_img[64 * 16];
    fill_pattern(small_img, 64u, 16u, 2);
    rv_u8 tiny_buf[256];
    memset(tiny_buf, 0xA5, sizeof(tiny_buf));
    rv_u32 fail_sz = rawv_lj92_encode_neon(small_img, 64u, 16u, tiny_buf, 120u);
    CHECK(fail_sz == 0u, "LJ92 returns 0 when output cap too small");
    int canary_ok = 1;
    for (size_t i = 120; i < sizeof(tiny_buf); ++i) {
        if (tiny_buf[i] != 0xA5u) canary_ok = 0;
    }
    CHECK(canary_ok == 1, "LJ92 never writes past output buffer cap");
}

static void test_bayer_stats(void) {
    rv_u16 buf[257];
    rv_u32 rng = 0x55AA1234u;
    rv_u16 ref_min = 4095u, ref_max = 0u;
    rv_u32 ref_nz = 0u;
    rv_u64 ref_sum = 0ULL;
    for (rv_u32 i = 0u; i < 257u; ++i) {
        buf[i] = (i % 19u == 0u) ? 0u : (rv_u16)((lcg_next(&rng) >> 20) & 0x0FFFu);
        if (buf[i] < ref_min) ref_min = buf[i];
        if (buf[i] > ref_max) ref_max = buf[i];
        if (buf[i] != 0u) ref_nz++;
        ref_sum += buf[i];
    }
    struct rawv_bayer_stats st;
    rawv_compute_bayer_stats(buf, 257u, &st);
    CHECK(st.min_val == ref_min, "bayer stats min matches ref");
    CHECK(st.max_val == ref_max, "bayer stats max matches ref");
    CHECK(st.nonzero_px == ref_nz, "bayer stats nonzero_px matches ref");
    CHECK(st.mean_val == (rv_u32)(ref_sum / 257ULL), "bayer stats mean matches ref");

    struct rawv_bayer_stats empty_st;
    rawv_compute_bayer_stats(buf, 0u, &empty_st);
    CHECK(empty_st.min_val == 0u && empty_st.max_val == 0u && empty_st.nonzero_px == 0u, "empty bayer stats zero");
}

static void test_ring_backpressure(void) {
    rv_u32 wr = 0u, rd = 0u, drops = 0u, slot = 99u;
    for (rv_u32 i = 0u; i < RAWV_RING_SLOTS; ++i) {
        int ok = rawv_ring_try_produce(&wr, rd, RAWV_RING_SLOTS, &drops, &slot);
        CHECK(ok == 1 && slot == i, "ring produce slot 0..7");
    }
    CHECK(rawv_ring_in_flight(wr, rd) == 8u, "ring full == 8");
    int drop_ok = rawv_ring_try_produce(&wr, rd, RAWV_RING_SLOTS, &drops, &slot);
    CHECK(drop_ok == 0 && drops == 1u && wr == 8u, "ring drops 9th frame cleanly when full");

    for (rv_u32 i = 0u; i < 3u; ++i) {
        int cok = rawv_ring_try_consume(wr, &rd, RAWV_RING_SLOTS, &slot);
        CHECK(cok == 1 && slot == i, "ring consume slots 0..2");
    }
    CHECK(rawv_ring_in_flight(wr, rd) == 5u, "ring in_flight == 5");
    for (rv_u32 i = 0u; i < 3u; ++i) {
        int pok = rawv_ring_try_produce(&wr, rd, RAWV_RING_SLOTS, &drops, &slot);
        CHECK(pok == 1 && slot == i, "ring wraps cleanly to slots 0..2");
    }
    CHECK(wr == 11u && rd == 3u && drops == 1u, "ring wrap counters exact");

    /* u32 sequence wrap-around near 0xFFFFFFFF */
    wr = 0xFFFFFFFDu; rd = 0xFFFFFFFDu; drops = 0u;
    for (rv_u32 i = 0u; i < 8u; ++i) {
        CHECK(rawv_ring_try_produce(&wr, rd, RAWV_RING_SLOTS, &drops, &slot) == 1, "ring u32 wrap produce");
    }
    CHECK(wr == 5u && rawv_ring_in_flight(wr, rd) == 8u, "ring u32 wrap in_flight == 8");
    CHECK(rawv_ring_try_produce(&wr, rd, RAWV_RING_SLOTS, &drops, &slot) == 0 && drops == 1u, "ring u32 wrap drop");
    CHECK(rawv_ring_try_consume(wr, &rd, RAWV_RING_SLOTS, &slot) == 1 && slot == 5u, "ring u32 wrap consume");
}

static int g_rv_mock_mmcaa = 0, g_rv_mock_calls = 0, g_rv_mock_bad = 0;
static int rv_mock_gdl(const char *dev) {
    g_rv_mock_calls++;
    if (!rawv_fsys_is_removable_dev(dev)) { g_rv_mock_bad++; return 'A'; }
    if (strcmp(dev, "/dev/mmcaa") == 0) return g_rv_mock_mmcaa;
    return 0;
}

static void test_fsys_0nand_guards(void) {
    CHECK(rawv_fsys_is_removable_dev("/nondev/rm2") == 1 && rawv_fsys_is_removable_dev("/nondev/rm1") == 1, "Ver. 2.01 /nondev/rm1..3 allowed");
    CHECK(rawv_fsys_is_removable_dev("/dev/mmcaa") == 1 && rawv_fsys_is_removable_dev("/dev/mmca") == 1, "mmcaa/mmca allowed");
    CHECK(rawv_fsys_is_removable_dev("/dev/mssdadp0") == 1, "mssdadp0 allowed");
    CHECK(rawv_fsys_is_removable_dev("/dev/nflasha15") == 0 && rawv_fsys_is_removable_dev("/dev/nflasha1") == 0, "NAND nflash blocked");
    g_rv_mock_mmcaa = 'A'; g_rv_mock_calls = 0; g_rv_mock_bad = 0;
    CHECK(rawv_fsys_probe_removable(rv_mock_gdl, 0x01u, 1) == 'A' && g_rv_mock_calls == 4 && g_rv_mock_bad == 0, "MBR /dev/mmcaa resolved A cleanly");
    CHECK(rawv_fsys_probe_removable(rv_mock_gdl, 0x02u, 1) == 0, "Unmounted /dev/mmcaa bit fails closed");
    CHECK(rawv_fsys_probe_removable(rv_mock_gdl, 0x00u, 0) == 'A', "Optional GetMountDrives (have_mask=0) works");
    g_rv_mock_mmcaa = 0; g_rv_mock_calls = 0;
    CHECK(rawv_fsys_probe_removable(rv_mock_gdl, 0xFFFFFFFFu, 1) == 0 && g_rv_mock_calls == 17 && g_rv_mock_bad == 0, "No SD fails closed after 17 removable probes (0 NAND)");
    CHECK(rawv_fsys_validate_sd_drive('A', 0x00000001u, 1) == 'A', "Fsys drive A mounted OK");
    CHECK(rawv_fsys_validate_sd_drive('b', 0x00000002u, 1) == 'B', "Fsys lowercase b -> B mounted OK");
    CHECK(rawv_fsys_validate_sd_drive('A', 0x00000002u, 1) == 0, "Fsys drive A unmounted -> fail closed");
    CHECK(rawv_fsys_validate_sd_drive(0,   0xFFFFFFFFu, 1) == 0, "Fsys drv==0 -> fail closed");
    CHECK(rawv_fsys_validate_sd_drive('/', 0xFFFFFFFFu, 1) == 0, "Fsys '/' -> fail closed");
    CHECK(rawv_fsys_validate_sd_drive('1', 0xFFFFFFFFu, 1) == 0, "Fsys '1' -> fail closed");

    char path[64];
    CHECK(rawv_fsys_build_path(path, sizeof(path), 'A', "/DCIM/107RAWV", "RAWV0001.MLV") > 0u, "build A: path");
    CHECK(strcmp(path, "A:/DCIM/107RAWV/RAWV0001.MLV") == 0, "exact Fsys path A:/DCIM/107RAWV/RAWV0001.MLV");
    CHECK(rawv_fsys_build_path(path, sizeof(path), 0, "/DCIM/107RAWV", "RAWV0001.MLV") == 0u, "reject drv=0");
    CHECK(rawv_fsys_build_path(path, 10u, 'A', "/DCIM/107RAWV", "RAWV0001.MLV") == 0u, "reject overflow cap");

    char nm[16];
    rawv_fmt_mlv_name(1u, nm);    CHECK(strcmp(nm, "RAWV0001.MLV") == 0, "fmt RAWV0001.MLV");
    rawv_fmt_mlv_name(42u, nm);   CHECK(strcmp(nm, "RAWV0042.MLV") == 0, "fmt RAWV0042.MLV");
    rawv_fmt_mlv_name(9999u, nm); CHECK(strcmp(nm, "RAWV9999.MLV") == 0, "fmt RAWV9999.MLV");
    rawv_fmt_mlv_name(0u, nm);    CHECK(strcmp(nm, "RAWV0001.MLV") == 0, "fmt 0 -> RAWV0001.MLV");
}

static rv_u32 rd_u32(const rv_u8 *p) {
    return (rv_u32)p[0] | ((rv_u32)p[1] << 8) | ((rv_u32)p[2] << 16) | ((rv_u32)p[3] << 24);
}

static void test_mlv_framing(void) {
    rv_u8 mlvi[MLV_SIZE_MLVI], rawi[MLV_SIZE_RAWI], wavi[MLV_SIZE_WAVI];
    rv_u8 rtci[MLV_SIZE_RTCI], expo[MLV_SIZE_EXPO], lens[MLV_SIZE_LENS];
    rv_u8 info[128], vidf[MLV_SIZE_VIDF_HDR];

    CHECK(rawv_mlv_write_mlvi(mlvi, 0x1122334455667788ULL, MLV_CLASS_RAW_LJ92, 0u, 1u, 0u, 24000u, 1001u) == MLV_SIZE_MLVI, "MLVI size");
    CHECK(memcmp(mlvi, "MLVI", 4) == 0 && rd_u32(mlvi + 4) == MLV_SIZE_MLVI, "MLVI tag & size");
    CHECK(memcmp(mlvi + 8, "v2.0", 4) == 0, "MLVI version v2.0");
    CHECK(mlvi[32] == (rv_u8)MLV_CLASS_RAW_LJ92, "MLVI LJ92 videoClass == 0x21");

    CHECK(rawv_mlv_write_rawi(rawi, 0ULL, 3504u, 1972u, 12u, 5256u, 5256u * 1972u, 512u, 4095u) == MLV_SIZE_RAWI, "RAWI size");
    CHECK(memcmp(rawi, "RAWI", 4) == 0 && rd_u32(rawi + 4) == MLV_SIZE_RAWI, "RAWI tag & size");
    CHECK(rd_u32(rawi + 40) == 12u && rd_u32(rawi + 44) == 512u && rd_u32(rawi + 48) == 4095u, "RAWI bpp/black/white");

    CHECK(rawv_mlv_write_wavi(wavi, 0ULL, 48000u, 24u, 2u) == MLV_SIZE_WAVI, "WAVI size");
    CHECK(memcmp(wavi, "WAVI", 4) == 0 && rd_u32(wavi + 4) == MLV_SIZE_WAVI, "WAVI tag & size");

    rv_u32 info_sz = rawv_mlv_write_info(info, sizeof(info), 0ULL, "SONY ILCE-7CM2 WAVE34");
    CHECK(info_sz > 16u && (info_sz & 3u) == 0u && memcmp(info, "INFO", 4) == 0 && rd_u32(info + 4) == info_sz, "INFO 4B aligned");

    CHECK(rawv_mlv_write_rtci(rtci, 0ULL, 126u, 11u, 24u, 14u, 30u, 15u) == MLV_SIZE_RTCI, "RTCI size");
    CHECK(rawv_mlv_write_expo(expo, 0ULL, 800u, 20833u) == MLV_SIZE_EXPO, "EXPO size");
    CHECK(rawv_mlv_write_lens(lens, 0ULL, 35u, 280u, "FE 35mm F1.8") == MLV_SIZE_LENS, "LENS size");

    rv_u32 pad = 99u;
    rv_u32 hsz = rawv_mlv_write_vidf_hdr(vidf, 41708ULL, 3u, 1001u, &pad);
    rv_u32 total = rd_u32(vidf + 4);
    CHECK(hsz == MLV_SIZE_VIDF_HDR && pad == 3u && total == MLV_SIZE_VIDF_HDR + 1004u && (total & 3u) == 0u, "VIDF 4B padding");
    CHECK(memcmp(vidf, "VIDF", 4) == 0 && rd_u32(vidf + 16) == 3u, "VIDF tag/size/frameNo");
}

static int emit_mlv_fixture(const char *path, rv_u32 w, rv_u32 h, rv_u32 bpp, int use_lj92, rv_u32 nframes) {
    FILE *f = fopen(path, "wb");
    if (!f) return 0;
    rv_u32 enc = (bpp == 12u) ? RAWV_ENC_12B_PACKED : RAWV_ENC_16B_UNCOMP;
    rv_u32 stride = rawv_line_stride(w, enc);
    rv_u32 fbytes = stride * h;
    rv_u8 blk[MLV_SIZE_RAWI];

    rawv_mlv_write_mlvi(blk, 0x5241575600000001ULL + (rv_u64)use_lj92 * 10ULL + bpp,
                        use_lj92 ? MLV_CLASS_RAW_LJ92 : MLV_CLASS_RAW_UNCOMP, 0u,
                        nframes, 0u, 24000u, 1001u);
    fwrite(blk, 1, MLV_SIZE_MLVI, f);
    rawv_mlv_write_rawi(blk, 0ULL, w, h, bpp, stride, fbytes, 512u, 4095u);
    fwrite(blk, 1, MLV_SIZE_RAWI, f);
    rawv_mlv_write_wavi(blk, 0ULL, 48000u, 24u, 2u);
    fwrite(blk, 1, MLV_SIZE_WAVI, f);
    rv_u32 isz = rawv_mlv_write_info(blk, sizeof(blk), 0ULL, "SONY ILCE-7CM2 FIXTURE");
    fwrite(blk, 1, isz, f);
    rawv_mlv_write_rtci(blk, 0ULL, 126u, 11u, 24u, 10u, 20u, 30u);
    fwrite(blk, 1, MLV_SIZE_RTCI, f);
    rawv_mlv_write_expo(blk, 0ULL, 800u, 20833u);
    fwrite(blk, 1, MLV_SIZE_EXPO, f);
    rawv_mlv_write_lens(blk, 0ULL, 35u, 280u, "FE 35mm F1.8");
    fwrite(blk, 1, MLV_SIZE_LENS, f);

    rv_u16 *img = (rv_u16 *)malloc(w * h * sizeof(rv_u16));
    rv_u8  *pay = (rv_u8  *)malloc(w * h * 4u + 4096u);
    if (!img || !pay) { free(img); free(pay); fclose(f); return 0; }

    for (rv_u32 fi = 0u; fi < nframes; ++fi) {
        fill_pattern(img, w, h, (int)(fi % 2u));
        rv_u32 psz = 0u;
        if (use_lj92) {
            psz = rawv_lj92_encode_neon(img, w, h, pay, w * h * 4u + 4096u);
        } else if (bpp == 12u) {
            memset(pay, 0, fbytes);
            for (rv_u32 y = 0u; y < h; ++y) {
                rawv_pack12_line_scalar(img + y * w, pay + y * stride, w);
            }
            psz = fbytes;
        } else {
            for (rv_u32 y = 0u; y < h; ++y) {
                for (rv_u32 x = 0u; x < w; ++x) {
                    rv_u16 v = img[y * w + x];
                    pay[y * stride + x * 2u + 0u] = (rv_u8)(v & 0xFFu);
                    pay[y * stride + x * 2u + 1u] = (rv_u8)(v >> 8);
                }
            }
            psz = fbytes;
        }
        rv_u8 vhdr[MLV_SIZE_VIDF_HDR];
        rv_u32 pad = 0u;
        rawv_mlv_write_vidf_hdr(vhdr, (rv_u64)fi * 41708ULL, fi, psz, &pad);
        rv_u8 zpad[4] = { 0, 0, 0, 0 };
        fwrite(vhdr, 1, MLV_SIZE_VIDF_HDR, f);
        fwrite(pay, 1, psz, f);
        if (pad) fwrite(zpad, 1, pad, f);
    }

    free(img); free(pay);
    fclose(f);
    return 1;
}

int main(int argc, char **argv) {
#if RAWV_HAS_NEON
    printf("TARGET=AArch64-NEON-SIMD\n");
#else
    printf("TARGET=Scalar-Reference\n");
#endif
    test_abi_and_stride();
    test_pack12_unpack12();
    test_lj92_codec();
    test_bayer_stats();
    test_ring_backpressure();
    test_fsys_0nand_guards();
    test_mlv_framing();

    if (argc == 3 && strcmp(argv[1], "--emit-mlv-dir") == 0) {
        char p1[512], p2[512], p3[512];
        snprintf(p1, sizeof(p1), "%s/fixture_12b.mlv", argv[2]);
        snprintf(p2, sizeof(p2), "%s/fixture_16b.mlv", argv[2]);
        snprintf(p3, sizeof(p3), "%s/fixture_lj92.mlv", argv[2]);
        CHECK(emit_mlv_fixture(p1, 64u, 48u, 12u, 0, 2u) == 1, "emit fixture_12b.mlv");
        CHECK(emit_mlv_fixture(p2, 64u, 48u, 16u, 0, 2u) == 1, "emit fixture_16b.mlv");
        CHECK(emit_mlv_fixture(p3, 64u, 48u, 12u, 1, 2u) == 1, "emit fixture_lj92.mlv");
    }

    printf("test_raw_video_v1: %d passed, %d failed\n", g_pass, g_fail);
    return g_fail == 0 ? 0 : 1;
}
