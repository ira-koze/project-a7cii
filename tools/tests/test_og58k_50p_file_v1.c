/*
 * test_og58k_50p_file_v1.c — Exhaustive Host x86_64 & QEMU AArch64 Unit Tests for
 *                            Wave 35 Feature B (`og58k_50p_file_c2_v1` libmpr.so Resolver)
 *
 * Compiles with `-O2 -Wall -Wextra -Werror -std=gnu11` on both Host x86_64 and
 * `aarch64-linux-musl -mcpu=cortex_a53 -static` under WSL2 QEMU!
 */
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "../src/og58k_50p_file_resolver.c"

static int g_pass = 0;
static int g_fail = 0;

#define CHK(cond, msg) do { \
    if (cond) { g_pass++; } \
    else { g_fail++; fprintf(stderr, "FAIL [line %d]: %s\n", __LINE__, (msg)); } \
} while (0)

static int is_4k_comb(uint32_t c) {
    return (c == 0u || c == 2u || c == 5u || c == 7u || c == 9u);
}

static int is_hd_comb(uint32_t c) {
    return (c == 1u || c == 3u || c == 6u || c == 8u || c == 10u);
}

int main(void) {
    uint32_t enc_58k_hits = 0u;
    uint32_t enc_hd_50_60_ok = 0u;
    uint32_t track_58k_hits = 0u;
    uint32_t elst_zero_hits = 0u;

    /* 1. Exhaustive 2,048-case SetEncOpenParam matrix: comb[0..15] x fr[0..15] x is_sub[0..1] x sq[0..3] */
    for (uint32_t comb = 0u; comb < 16u; ++comb) {
        for (uint32_t fr = 0u; fr < 16u; ++fr) {
            for (uint32_t is_sub = 0u; is_sub < 2u; ++is_sub) {
                for (uint32_t sq = 0u; sq < 4u; ++sq) {
                    uint32_t got = p58f_resolve_enc_packed(comb, fr, is_sub, sq);
                    uint32_t stock = p58f_stock_wh(comb);
                    int expect_58k = (is_4k_comb(comb) && fr == 5u && is_sub == 0u && sq == 0u);
                    uint32_t exp = expect_58k ? ((2400u << 16) | 5760u) : stock;
                    CHK(got == exp, "enc resolver exact match");
                    if (expect_58k) enc_58k_hits++;
                    if (is_hd_comb(comb) && (fr == 5u || fr == 7u) && is_sub == 0u && sq == 0u) {
                        CHK(got == ((1080u << 16) | 1920u), "FF 3.5K 1080p 50/60p keeps exact 1920x1080");
                        enc_hd_50_60_ok++;
                    }
                }
            }
        }
    }
    CHK(enc_58k_hits == 5u, "Exactly 5 PAL 50p 4K main combs map to 5760x2400");
    CHK(enc_hd_50_60_ok == 10u, "All 10 1080p 50p/59.94p main combs stay native 1920x1080");

    /* 2. Exhaustive 1,024-case MP4TrackMerge matrix */
    for (uint32_t cid = 0u; cid < 16u; ++cid) {
        for (uint32_t fr = 0u; fr < 16u; ++fr) {
            for (uint32_t sq = 0u; sq < 4u; ++sq) {
                uint32_t got = p58f_resolve_track_packed(cid, fr, sq);
                int expect_58k = (is_4k_comb(cid) && fr == 5u && sq == 0u);
                uint32_t exp = expect_58k ? ((2400u << 16) | 5760u) : 0u;
                CHK(got == exp, "track resolver exact match");
                if (expect_58k) track_58k_hits++;
            }
        }
    }
    CHK(track_58k_hits == 5u, "Exactly 5 PAL 50p 4K track cases rewrite to 5760x2400");

    /* 3. Exhaustive 1,024-case conditional HEVC_elst matrix */
    for (uint32_t comb = 0u; comb < 16u; ++comb) {
        for (uint32_t fr = 0u; fr < 16u; ++fr) {
            for (uint32_t sq = 0u; sq < 4u; ++sq) {
                uint32_t got = p58f_resolve_elst(0x2000u, comb, fr, sq);
                int expect_zero = ((comb == 5u || comb == 7u) && fr == 5u && sq == 0u);
                CHK(got == (expect_zero ? 0u : 0x2000u), "HEVC elst gated strictly to PAL 50p HEVC");
                if (expect_zero) elst_zero_hits++;
            }
        }
    }
    CHK(elst_zero_hits == 2u, "Exactly 2 HEVC PAL 50p combs zero elst");

    /* 4. Buffer-boundary verification of p58f_apply_enc_open_param */
    uint8_t enc_buf[128];
    uint8_t in_buf[0x800];
    memset(enc_buf, 0xA5, sizeof(enc_buf));
    memset(in_buf, 0, sizeof(in_buf));

    /* PAL 50p (fr=5) at offset 0x770 (Main) -> 5760x2400 */
    uint32_t fr5 = 5u;
    memcpy(in_buf + 0x770, &fr5, 4u);
    p58f_apply_enc_open_param(enc_buf, in_buf, 5u, 0x770u, 0u, 0u);
    uint16_t out_w = (uint16_t)(enc_buf[0x68] | ((uint16_t)enc_buf[0x69] << 8));
    uint16_t out_h = (uint16_t)(enc_buf[0x6a] | ((uint16_t)enc_buf[0x6b] << 8));
    CHK(out_w == 5760u && out_h == 2400u, "apply_enc_open_param writes 5760x2400 @ +0x68/+0x6a");
    CHK(enc_buf[0x67] == 0xA5 && enc_buf[0x6c] == 0xA5, "no out-of-bounds buffer corruption");

    /* NTSC 59.94p (fr=7) at offset 0x770 -> 3840x2160 stock! */
    uint32_t fr7 = 7u;
    memcpy(in_buf + 0x770, &fr7, 4u);
    p58f_apply_enc_open_param(enc_buf, in_buf, 5u, 0x770u, 0u, 0u);
    out_w = (uint16_t)(enc_buf[0x68] | ((uint16_t)enc_buf[0x69] << 8));
    out_h = (uint16_t)(enc_buf[0x6a] | ((uint16_t)enc_buf[0x6b] << 8));
    CHK(out_w == 3840u && out_h == 2160u, "NTSC 59.94p 4K stays 3840x2160 stock");

    /* Proxy stream (is_sub=1) at PAL 50p -> stays 3840x2160/stock (never rewritten!) */
    memcpy(in_buf + 0x78c, &fr5, 4u);
    p58f_apply_enc_open_param(enc_buf, in_buf, 5u, 0x78cu, 1u, 0u);
    out_w = (uint16_t)(enc_buf[0x68] | ((uint16_t)enc_buf[0x69] << 8));
    out_h = (uint16_t)(enc_buf[0x6a] | ((uint16_t)enc_buf[0x6b] << 8));
    CHK(out_w == 3840u && out_h == 2160u, "Proxy stream (is_sub=1) stays stock");

#if defined(__aarch64__)
    printf("TARGET=AArch64 ");
#else
    printf("TARGET=Host-x86_64 ");
#endif
    printf("og58k_50p_file_v1 tests: %d passed, %d failed (58k_enc=%u hd_ok=%u 58k_trk=%u elst0=%u)\n",
           g_pass, g_fail, enc_58k_hits, enc_hd_50_60_ok, track_58k_hits, elst_zero_hits);
    return g_fail ? 1 : 0;
}
