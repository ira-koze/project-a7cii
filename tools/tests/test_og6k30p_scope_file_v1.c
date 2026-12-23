/*
 * test_og6k30p_scope_file_v1.c — Stage 2 Clean-Room Exhaustive Unit Test (Host x86_64 + WSL2 AArch64 QEMU)
 * Verifies og6k30p_scope_file_resolver.c across full comb x fr x is_sub x sq_mode matrix + stsd/PROF 5760 check.
 * Compile: -O2 -Wall -Wextra -Werror (always-active CHECK macro; never compiled out by NDEBUG!)
 */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

extern uint32_t k6f_resolve_enc_packed(uint32_t comb, uint32_t fr, uint32_t is_sub, uint32_t sq_mode);
extern void     k6f_apply_enc_open_param(uint8_t *enc_out, const uint8_t *in_param, uint32_t comb,
                                         uint32_t fr_offset, uint32_t is_sub, uint32_t sq_mode);
extern uint32_t k6f_resolve_track_packed(uint32_t case_id, uint32_t fr, uint32_t sq_mode);
extern uint32_t k6f_resolve_elst(uint32_t stock_val, uint32_t comb, uint32_t fr, uint32_t sq_mode);

static uint32_t g_checks = 0u;

#define CHECK(cond) do { \
    g_checks++; \
    if (!(cond)) { \
        fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
        return 1; \
    } \
} while (0)

static int is_4k_comb(uint32_t c) {
    return (c == 0u || c == 2u || c == 5u || c == 7u || c == 9u);
}

static uint32_t expected_stock_wh(uint32_t c) {
    if (is_4k_comb(c)) return (2160u << 16) | 3840u;
    if (c == 1u || c == 3u || c == 6u || c == 8u || c == 10u) return (1080u << 16) | 1920u;
    if (c == 4u)  return (4320u << 16) | 7680u;
    if (c == 11u) return (720u  << 16) | 1280u;
    if (c == 12u) return (2160u << 16) | 4096u;
    return 0u;
}

static int simulated_stsd_prof_width_ok(uint32_t w) {
    /* Mirrors libmpr.so 0x220860..0x220870 & 0x222474..0x222488 with patched 0x1e00 -> 0x1680 (5760) */
    if (w == 4096u) return 1;
    if (w == 5760u) return 1;
    if (w == 3840u || w == 1920u || w == 1280u) return 1;
    return 0;
}

int main(void) {
    uint32_t enc_cases = 0u;
    uint32_t enc_6k_hits = 0u;
    uint32_t trk_cases = 0u;
    uint32_t trk_6k_hits = 0u;
    uint32_t elst_cases = 0u;
    uint32_t elst_zero_hits = 0u;

    /* 1. Exhaustive comb [0..15] x fr [0..15] x is_sub [0..1] x sq_mode [0..3] = 2048 cases */
    for (uint32_t comb = 0u; comb < 16u; comb++) {
        for (uint32_t fr = 0u; fr < 16u; fr++) {
            for (uint32_t is_sub = 0u; is_sub < 2u; is_sub++) {
                for (uint32_t sq = 0u; sq < 4u; sq++) {
                    uint32_t got = k6f_resolve_enc_packed(comb, fr, is_sub, sq);
                    uint32_t exp = expected_stock_wh(comb);
                    int active = (is_sub == 0u && sq == 0u && fr == 3u && is_4k_comb(comb));
                    if (active) {
                        exp = (2400u << 16) | 5760u;
                        enc_6k_hits++;
                    }
                    CHECK(got == exp);

                    /* Also verify k6f_apply_enc_open_param struct writes at +0x68/+0x6a */
                    uint8_t enc_out[0x80];
                    uint8_t in_param[0x800];
                    memset(enc_out, 0xA5, sizeof(enc_out));
                    memset(in_param, 0x00, sizeof(in_param));
                    uint32_t fr_off = is_sub ? 0x78cu : 0x770u;
                    memcpy(in_param + fr_off, &fr, sizeof(fr));
                    k6f_apply_enc_open_param(enc_out, in_param, comb, fr_off, is_sub, sq);
                    if (exp == 0u) {
                        CHECK(enc_out[0x68] == 0xA5 && enc_out[0x69] == 0xA5);
                        CHECK(enc_out[0x6a] == 0xA5 && enc_out[0x6b] == 0xA5);
                    } else {
                        uint16_t w = 0u, h = 0u;
                        memcpy(&w, enc_out + 0x68, 2u);
                        memcpy(&h, enc_out + 0x6a, 2u);
                        CHECK(w == (uint16_t)(exp & 0xffffu));
                        CHECK(h == (uint16_t)(exp >> 16));
                    }
                    CHECK(enc_out[0x67] == 0xA5 && enc_out[0x6c] == 0xA5);
                    enc_cases++;
                }
            }
        }
    }
    CHECK(enc_cases == 2048u);
    CHECK(enc_6k_hits == 5u);

    /* 2. Exhaustive MP4TrackMerge matrix: case_id [0..15] x fr [0..15] x sq_mode [0..3] = 1024 cases */
    for (uint32_t cid = 0u; cid < 16u; cid++) {
        for (uint32_t fr = 0u; fr < 16u; fr++) {
            for (uint32_t sq = 0u; sq < 4u; sq++) {
                uint32_t got = k6f_resolve_track_packed(cid, fr, sq);
                uint32_t exp = 0u;
                if (sq == 0u && fr == 3u && is_4k_comb(cid)) {
                    exp = (2400u << 16) | 5760u;
                    trk_6k_hits++;
                }
                CHECK(got == exp);
                trk_cases++;
            }
        }
    }
    CHECK(trk_cases == 1024u);
    CHECK(trk_6k_hits == 5u);

    /* 3. Exhaustive HEVC_elst_gate matrix: stock_val [1..2] x comb [0..15] x fr [0..15] x sq [0..3] = 2048 cases */
    for (uint32_t sv = 1u; sv <= 2u; sv++) {
        for (uint32_t comb = 0u; comb < 16u; comb++) {
            for (uint32_t fr = 0u; fr < 16u; fr++) {
                for (uint32_t sq = 0u; sq < 4u; sq++) {
                    uint32_t got = k6f_resolve_elst(sv, comb, fr, sq);
                    uint32_t exp = sv;
                    if (sq == 0u && fr == 3u && (comb == 5u || comb == 7u)) {
                        exp = 0u;
                        elst_zero_hits++;
                    }
                    CHECK(got == exp);
                    elst_cases++;
                }
            }
        }
    }
    CHECK(elst_cases == 2048u);
    CHECK(elst_zero_hits == 4u);

    /* 4. Explicit regression assertions: PAL 25p (fr=2), NTSC 23.98p (fr=0), 59.94p (fr=7), 120p (fr=9), Proxy, S&Q */
    CHECK(k6f_resolve_enc_packed(5u, 0u, 0u, 0u) == ((2160u << 16) | 3840u)); /* 23.98p stock */
    CHECK(k6f_resolve_enc_packed(5u, 2u, 0u, 0u) == ((2160u << 16) | 3840u)); /* PAL 25p stock */
    CHECK(k6f_resolve_enc_packed(5u, 3u, 0u, 0u) == ((2400u << 16) | 5760u)); /* NTSC 29.97p 6K! */
    CHECK(k6f_resolve_enc_packed(5u, 3u, 1u, 0u) == ((2160u << 16) | 3840u)); /* Proxy stock */
    CHECK(k6f_resolve_enc_packed(5u, 3u, 0u, 1u) == ((2160u << 16) | 3840u)); /* S&Q stock */
    CHECK(k6f_resolve_enc_packed(5u, 3u, 0u, 2u) == ((2160u << 16) | 3840u)); /* Time-Lapse stock */
    CHECK(k6f_resolve_enc_packed(1u, 3u, 0u, 0u) == ((1080u << 16) | 1920u)); /* 1080p 30p stock */
    CHECK(k6f_resolve_enc_packed(5u, 7u, 0u, 0u) == ((2160u << 16) | 3840u)); /* 59.94p stock */
    CHECK(simulated_stsd_prof_width_ok(5760u) == 1);
    CHECK(simulated_stsd_prof_width_ok(3840u) == 1);
    CHECK(simulated_stsd_prof_width_ok(4096u) == 1);
    CHECK(simulated_stsd_prof_width_ok(6912u) == 0);

    printf("PASS test_og6k30p_scope_file_v1: checks=%u enc=%u (6k=%u) track=%u (6k=%u) elst=%u (zero=%u) stsd/PROF=5760 OK\n",
           g_checks, enc_cases, enc_6k_hits, trk_cases, trk_6k_hits, elst_cases, elst_zero_hits);
    return 0;
}
