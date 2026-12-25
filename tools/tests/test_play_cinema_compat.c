/*
 * test_play_cinema_compat.c — Host & WSL2 QEMU AArch64 Verification Suite for
 *                             `play_cinema_compat_c2_v1` (Wave 19 Mission 1)
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "play_cinema_compat.h"

static int g_pass = 0, g_fail = 0;

#define CHECK(cond, msg) do { \
    if (cond) { g_pass++; } \
    else { g_fail++; fprintf(stderr, "FAIL [%s:%d]: %s\n", __FILE__, __LINE__, (msg)); } \
} while (0)

struct mem_file {
    const pcc_u8 *buf;
    pcc_u64       len;
    pcc_u32       reads;
};

static pcc_s64 mem_read_at(void *ctx, pcc_u64 off, void *dst, pcc_u32 len) {
    struct mem_file *mf = (struct mem_file *)ctx;
    mf->reads++;
    if (off >= mf->len) return 0;
    pcc_u64 avail = mf->len - off;
    if ((pcc_u64)len > avail) len = (pcc_u32)avail;
    memcpy(dst, mf->buf + off, len);
    return (pcc_s64)len;
}

static void wr_be32(pcc_u8 *p, pcc_u32 v) {
    p[0] = (pcc_u8)(v >> 24); p[1] = (pcc_u8)(v >> 16);
    p[2] = (pcc_u8)(v >> 8);  p[3] = (pcc_u8)(v);
}

static void wr_be16(pcc_u8 *p, pcc_u16 v) {
    p[0] = (pcc_u8)(v >> 8);  p[1] = (pcc_u8)(v);
}

static void wr_be64(pcc_u8 *p, pcc_u64 v) {
    wr_be32(p, (pcc_u32)(v >> 32));
    wr_be32(p + 4, (pcc_u32)v);
}

/* Build a synthetic MP4 in RAM with:
 *   - ftyp (24 B)
 *   - 64-bit largesize mdat (16 B header + mdat_pad B)
 *   - moov containing:
 *       * udta box of udta_pad B (e.g. 400 KB -> exceeds play57proxy_v2's 256 KB linear cap!)
 *       * audio trak ('mp4a' sample entry) BEFORE video trak
 *       * video trak -> mdia -> minf -> stbl -> stsd -> fourcc (width x height) */
static pcc_u8 *build_synthetic_mp4(pcc_u32 udta_pad, pcc_u32 mdat_pad,
                                   pcc_u32 fourcc, pcc_u16 w, pcc_u16 h,
                                   pcc_u64 *out_len) {
    pcc_u32 stsd_sz  = 8u + 8u + 44u;                  /* 60 B */
    pcc_u32 stbl_sz  = 8u + stsd_sz;                   /* 68 B */
    pcc_u32 minf_sz  = 8u + stbl_sz;                   /* 76 B */
    pcc_u32 mdia_sz  = 8u + minf_sz;                   /* 84 B */
    pcc_u32 vtrk_sz  = 8u + mdia_sz;                   /* 92 B */
    pcc_u32 atrk_sz  = 8u + mdia_sz;                   /* 92 B (audio track first!) */
    pcc_u32 udta_sz  = 8u + udta_pad;
    pcc_u32 moov_sz  = 8u + udta_sz + atrk_sz + vtrk_sz;
    pcc_u32 ftyp_sz  = 24u;
    pcc_u32 mdat_sz  = 16u + mdat_pad;                 /* 64-bit largesize! */
    pcc_u64 total    = (pcc_u64)ftyp_sz + mdat_sz + moov_sz;

    pcc_u8 *buf = (pcc_u8 *)calloc(1, (size_t)total);
    if (!buf) return NULL;
    pcc_u64 p = 0;

    /* ftyp */
    wr_be32(buf + p, ftyp_sz); wr_be32(buf + p + 4, 0x66747970u); p += ftyp_sz;

    /* 64-bit largesize mdat */
    wr_be32(buf + p, 1u); wr_be32(buf + p + 4, 0x6d646174u);
    wr_be64(buf + p + 8, (pcc_u64)mdat_sz); p += mdat_sz;

    /* moov */
    wr_be32(buf + p, moov_sz); wr_be32(buf + p + 4, 0x6d6f6f76u); p += 8;

    /* udta (giant padding before video trak!) */
    wr_be32(buf + p, udta_sz); wr_be32(buf + p + 4, 0x75647461u); p += udta_sz;

    /* audio trak (must be skipped cleanly without aborting!) */
    wr_be32(buf + p, atrk_sz); wr_be32(buf + p + 4, 0x7472616bu); p += 8;
    wr_be32(buf + p, mdia_sz); wr_be32(buf + p + 4, 0x6d646961u); p += 8;
    wr_be32(buf + p, minf_sz); wr_be32(buf + p + 4, 0x6d696e66u); p += 8;
    wr_be32(buf + p, stbl_sz); wr_be32(buf + p + 4, 0x7374626cu); p += 8;
    wr_be32(buf + p, stsd_sz); wr_be32(buf + p + 4, 0x73747364u); p += 8;
    wr_be32(buf + p + 4, 1u); /* entry_count */
    wr_be32(buf + p + 8, 44u); wr_be32(buf + p + 12, 0x6d703461u /* 'mp4a' */);
    p += stsd_sz - 8u;

    /* video trak */
    wr_be32(buf + p, vtrk_sz); wr_be32(buf + p + 4, 0x7472616bu); p += 8;
    wr_be32(buf + p, mdia_sz); wr_be32(buf + p + 4, 0x6d646961u); p += 8;
    wr_be32(buf + p, minf_sz); wr_be32(buf + p + 4, 0x6d696e66u); p += 8;
    wr_be32(buf + p, stbl_sz); wr_be32(buf + p + 4, 0x7374626cu); p += 8;
    wr_be32(buf + p, stsd_sz); wr_be32(buf + p + 4, 0x73747364u); p += 8;
    wr_be32(buf + p + 4, 1u); /* entry_count */
    wr_be32(buf + p + 8, 44u); wr_be32(buf + p + 12, fourcc);
    wr_be16(buf + p + 8 + 32, w);
    wr_be16(buf + p + 8 + 34, h);
    p += stsd_sz - 8u;

    *out_len = total;
    return buf;
}

static void test_prof_compat(void) {
    struct pcc_prof_in in;
    pcc_u32 out = 0;

    /* 1. 5.7K 2.40:1 HEVC 23.976p 4:2:2 10-bit (stock returned 3) */
    memset(&in, 0, sizeof(in));
    in.fourcc = PCC_FOURCC_HVC1; in.width = 5760; in.height = 2400;
    in.chroma = 2; in.bit_depth = 10; in.fps_q16 = 0x17f9dcu; in.bitrate_kbps = 200000;
    CHECK(pcc_prof_read_compat(3u, &in, &out) == 0u && out == 0x24b4u, "5.7K 2.40:1 HEVC 4:2:2 23.976p -> 0x24b4");

    /* 2. 6.9K 2.40:1 HEVC 24.000p 4:2:0 10-bit (stock returned 3 for both 6912 and 24.000p!) */
    memset(&in, 0, sizeof(in));
    in.fourcc = PCC_FOURCC_HVC1; in.width = 6912; in.height = 2880;
    in.chroma = 1; in.bit_depth = 10; in.fps_q16 = 0x180000u; in.bitrate_kbps = 200000;
    CHECK(pcc_prof_read_compat(3u, &in, &out) == 0u && out == 0x22b4u, "6.9K 2.40:1 HEVC 24.000p 4:2:0 -> 0x22b4");

    /* 3. 5.7K 2.40:1 AVC 4:2:2 10-bit 59.94p */
    memset(&in, 0, sizeof(in));
    in.fourcc = PCC_FOURCC_AVC1; in.width = 5760; in.height = 2400;
    in.chroma = 2; in.bit_depth = 10; in.fps_q16 = 0x3bf0a6u; in.bitrate_kbps = 280000;
    CHECK(pcc_prof_read_compat(3u, &in, &out) == 0u && out == 0x017a0034u, "5.7K 2.40:1 AVC 4:2:2 59.94p -> 0x017a0034");

    /* 4. 4K 2.40:1 / 3:2 Pro Bitrate 200M@24p AVC 4:2:2 10-bit (stock silently downgraded to 0x01640033!) */
    memset(&in, 0, sizeof(in));
    in.fourcc = PCC_FOURCC_AVC1; in.width = 3840; in.height = 1600;
    in.chroma = 2; in.bit_depth = 10; in.fps_q16 = 0x17f9dcu; in.bitrate_kbps = 200000;
    out = 0x01640033u; /* simulated stock silent downgrade */
    CHECK(pcc_prof_read_compat(0u, &in, &out) == 0u && out == 0x017a0033u, "Pro-Bitrate 4:2:2 10-bit silent downgrade fixed -> 0x017a0033");

    /* 5. 1280x720 HEVC proxy (stock returned 3!) */
    memset(&in, 0, sizeof(in));
    in.fourcc = PCC_FOURCC_HVC1; in.width = 1280; in.height = 720;
    in.chroma = 1; in.bit_depth = 8; in.fps_q16 = 0x17f9dcu; in.bitrate_kbps = 9000;
    CHECK(pcc_prof_read_compat(3u, &in, &out) == 0u && out == 0x0278u, "1280x720 HEVC proxy -> 0x0278");

    /* 6. 1920x1080 HEVC 4:2:2 59.94p (stock returned 3!) */
    memset(&in, 0, sizeof(in));
    in.fourcc = PCC_FOURCC_HVC1; in.width = 1920; in.height = 1080;
    in.chroma = 2; in.bit_depth = 10; in.fps_q16 = 0x3bf0a6u; in.bitrate_kbps = 50000;
    CHECK(pcc_prof_read_compat(3u, &in, &out) == 0u && out == 0x047bu, "1080p 4:2:2 HEVC 59.94p -> 0x047b");

    /* 7. 4K/5.7K All-Intra custom bitrate (stock returned 3!) */
    memset(&in, 0, sizeof(in));
    in.fourcc = PCC_FOURCC_AVC1; in.width = 5760; in.height = 2400;
    in.chroma = 2; in.bit_depth = 10; in.all_intra = 1; in.fps_q16 = 0x17f9dcu; in.bitrate_kbps = 350000;
    CHECK(pcc_prof_read_compat(3u, &in, &out) == 0u && out == 0x007a1033u, "5.7K All-Intra custom bitrate -> 0x007a1033");

    /* 8. Stock passthrough untouched */
    memset(&in, 0, sizeof(in));
    in.fourcc = PCC_FOURCC_HVC1; in.width = 3840; in.height = 2160;
    in.chroma = 1; in.bit_depth = 10; in.fps_q16 = 0x17f9dcu;
    out = 0x2296u;
    CHECK(pcc_prof_read_compat(0u, &in, &out) == 0u && out == 0x2296u, "Stock 4K HEVC passthrough untouched");
}

static void test_quality_level_fallback(void) {
    CHECK(pcc_quality_level_fallback(0x0eu, 200u, 0u) == 0xffu, "vpc==0xe stays 0xff (invalid)");
    CHECK(pcc_quality_level_fallback(0x05u, 0u, 0u)   == 0xffu, "bitrate==0 stays 0xff");
    CHECK(pcc_quality_level_fallback(0x07u, 200u, 0u) == 0x33u, "200M LongGOP -> 0x33 (4K 10-bit)");
    CHECK(pcc_quality_level_fallback(0x0bu, 200u, 0u) == 0x3cu, "200M Intra -> 0x3c");
    CHECK(pcc_quality_level_fallback(0x0bu, 350u, 0u) == 0x3du, "350M Intra -> 0x3d");
    CHECK(pcc_quality_level_fallback(0x03u, 33u,  0u) == 0x29u, "33M custom HD -> 0x29");
    CHECK(pcc_quality_level_fallback(0x03u, 9u,   0u) == 0x28u, "9M proxy -> 0x28");
}

static void test_boxaware_mp4_and_proxy(void) {
    pcc_u64 flen = 0;
    /* 400 KB udta inside moov (> 256 KB play57proxy_v2 cap!) + 64-bit largesize mdat + audio track first */
    pcc_u8 *mp4 = build_synthetic_mp4(400u * 1024u, 64u * 1024u, PCC_FOURCC_HVC1, 5760u, 2400u, &flen);
    CHECK(mp4 != NULL, "alloc synthetic 400KB-moov 5.7K 2.40:1 MP4");
    struct mem_file mf = { mp4, flen, 0 };
    struct pcc_reader rd = { mem_read_at, &mf, flen };

    pcc_u32 probed = pcc_mp4_probe_boxaware(&rd);
    CHECK(PCC_PROBE_W(probed) == 5760u && PCC_PROBE_H(probed) == 2400u && PCC_PROBE_CODEC(probed) == 2u,
          "Box-aware prober parses 5760x2400 HEVC past 400 KB udta + 64-bit mdat + audio-first trak");
    CHECK(mf.reads <= 20u, "Box-aware prober finishes in O(1) <= 20 header reads (no linear scan!)");
    CHECK(pcc_classify_aspect(5760u, 2400u) == PCC_ASPECT_240_1, "5760x2400 classified as 2.40:1");
    free(mp4);

    /* 6.9K 2.40:1 AVC1 with 512 KB udta inside moov */
    mp4 = build_synthetic_mp4(512u * 1024u, 128u * 1024u, PCC_FOURCC_AVC1, 6912u, 2880u, &flen);
    CHECK(mp4 != NULL, "alloc synthetic 512KB-moov 6.9K 2.40:1 MP4");
    mf.buf = mp4; mf.len = flen; mf.reads = 0; rd.file_size = flen;
    probed = pcc_mp4_probe_boxaware(&rd);
    CHECK(PCC_PROBE_W(probed) == 6912u && PCC_PROBE_H(probed) == 2880u && PCC_PROBE_CODEC(probed) == 1u,
          "Box-aware prober parses 6912x2880 AVC1 past 512 KB udta");
    CHECK(PCC_ASPECT_16_9  == 0x50420000u, "PCC_ASPECT_16_9 matches evf_dsq ABI 0x50420000");
    CHECK(PCC_ASPECT_3_2   == 0x50420203u, "PCC_ASPECT_3_2 matches evf_dsq ABI 0x50420203");
    CHECK(PCC_ASPECT_240_1 == 0x5042050cu, "PCC_ASPECT_240_1 matches evf_dsq ABI 0x5042050c");
    CHECK(pcc_classify_aspect(6912u, 2880u) == PCC_ASPECT_240_1, "6912x2880 classified as 2.40:1");
    CHECK(pcc_classify_aspect(5760u, 3840u) == PCC_ASPECT_3_2,   "5760x3840 classified as 3:2");
    CHECK(pcc_classify_aspect(3840u, 2160u) == PCC_ASPECT_16_9,  "3840x2160 classified as 16:9");
    free(mp4);

    /* Case-insensitive /CLIP/ + S03/S01/S02/S04 proxy path derivation */
    char out[256];
    CHECK(pcc_derive_proxy_path("/av/PRIVATE/M4ROOT/CLIP/C0042.MP4", 0, out, sizeof(out)) == 1 &&
          strcmp(out, "/av/PRIVATE/M4ROOT/SUB/C0042S03.MP4") == 0, "S03 proxy path");
    CHECK(pcc_derive_proxy_path("/av/PRIVATE/M4ROOT/CLIP/C0042.MP4", 2, out, sizeof(out)) == 1 &&
          strcmp(out, "/av/PRIVATE/M4ROOT/SUB/C0042S02.MP4") == 0, "S02 proxy path");
    CHECK(pcc_derive_proxy_path("/av/PRIVATE/M4ROOT/CLIP/C0042.MP4", 3, out, sizeof(out)) == 1 &&
          strcmp(out, "/av/PRIVATE/M4ROOT/SUB/C0042S04.MP4") == 0, "S04 proxy path");
    CHECK(pcc_derive_proxy_path("/av/private/m4root/clip/c0042.mp4", 0, out, sizeof(out)) == 1 &&
          strcmp(out, "/av/private/m4root/SUB/c0042S03.MP4") == 0, "lowercase /clip/ matched");
}

static void test_avcam_aspect(void) {
    CHECK(pcc_avcam_get_aspect_ratio_compat(3840u, 2160u) == 2u, "Stock 3840x2160 -> 2");
    CHECK(pcc_avcam_get_aspect_ratio_compat(4096u, 2160u) == 5u, "Stock 4096x2160 -> 5");
    CHECK(pcc_avcam_get_aspect_ratio_compat(3840u, 2560u) == 2u, "4K 3:2 OG 3840x2560 -> 2");
    CHECK(pcc_avcam_get_aspect_ratio_compat(3840u, 1600u) == 2u, "4K 2.40:1 3840x1600 -> 2");
    CHECK(pcc_avcam_get_aspect_ratio_compat(1920u, 1280u) == 2u, "1080p 3:2 1920x1280 -> 2");
    CHECK(pcc_avcam_get_aspect_ratio_compat(5760u, 2400u) == 2u, "5.7K 2.40:1 5760x2400 -> 2");
    CHECK(pcc_avcam_get_aspect_ratio_compat(6912u, 2880u) == 2u, "6.9K 2.40:1 6912x2880 -> 2");
    CHECK(pcc_avcam_get_aspect_ratio_compat(999u,  777u)  == 6u, "Invalid dims -> 6 (UNKNOWN)");
}

int main(void) {
    test_prof_compat();
    test_quality_level_fallback();
    test_boxaware_mp4_and_proxy();
    test_avcam_aspect();
    printf("play_cinema_compat tests: %d passed, %d failed\n", g_pass, g_fail);
    return g_fail ? 1 : 0;
}
