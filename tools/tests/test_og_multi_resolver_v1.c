/*
 * test_og_multi_resolver_v1.c — Exhaustive host C unit test for og_multi_resolver_v1.c
 * Tests ALL 6 modes + cold-boot 0 + corrupt values x NTSC/PAL x 15 combs x 12 FRs x 3 sq_modes x proxy/main!
 */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(c) do { if (!(c)) { fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); exit(1); } } while (0)

extern uint32_t og_resolve_enc_packed_multi(uint32_t comb, uint32_t fr, uint32_t is_sub,
                                            uint32_t sq_mode, uint32_t family, uint32_t mode_reg);
extern void og_apply_enc_open_param_multi(uint8_t *enc_out, const uint8_t *in_param, uint32_t comb,
                                          uint32_t fr_offset, uint32_t is_sub, uint32_t sq_mode,
                                          uint32_t family, uint32_t mode_reg);
extern uint32_t og_resolve_track_packed_multi(uint32_t case_id, uint32_t fr, uint32_t br_enum,
                                              uint32_t sq_mode, uint32_t family, uint32_t mode_reg);
extern uint32_t og_resolve_elst_multi(uint32_t stock_val, uint32_t comb, uint32_t fr,
                                      uint32_t sq_mode, uint32_t family, uint32_t mode_reg);

static int is_4k_comb(uint32_t c) { return c == 0u || c == 2u || c == 5u || c == 7u || c == 9u; }
static int is_hd_og_comb(uint32_t c) { return c == 1u || c == 3u || c == 10u; }
static int is_proxy_br(uint32_t b) { return b == 2u || b == 6u || (b >= 26u && b <= 30u); }

static uint32_t stock_wh_ref(uint32_t c) {
    if (is_4k_comb(c)) return (2160u << 16) | 3840u;
    if (c == 1u || c == 3u || c == 6u || c == 8u || c == 10u) return (1080u << 16) | 1920u;
    if (c == 4u || c == 13u) return (4320u << 16) | 7680u;
    if (c == 11u) return (720u << 16) | 1280u;
    if (c == 12u) return (2160u << 16) | 4096u;
    return 0u;
}

int main(void) {
    const uint32_t regs[] = {
        0x00000000u, /* cold boot -> Mode 1 (4K 3:2) */
        0x4f470000u, /* Mode 0: Off 16:9 */
        0x4f470001u, /* Mode 1: 4K 3:2 (3840x2560) */
        0x4f470002u, /* Mode 2: 5.7K 3:2 (5760x3840) */
        0x4f470003u, /* Mode 3: 6.9K 2.4:1 (6912x2880) */
        0x4f470004u, /* Mode 4: 5.7K 2.4:1 (5760x2400) */
        0x4f470005u, /* Mode 5: 4K 2.4:1 (3840x1600) */
        0x4f470006u, /* invalid -> Off */
        0x4f46ffffu, /* underflow -> Off */
        0x12345678u, /* corrupt -> Off */
    };
    const uint32_t exp_mode[] = { 1u, 0u, 1u, 2u, 3u, 4u, 5u, 0u, 0u, 0u };
    const uint32_t main_wh[]  = {
        0u,
        (2560u << 16) | 3840u,
        (3840u << 16) | 5760u,
        (2880u << 16) | 6912u,
        (2400u << 16) | 5760u,
        (1600u << 16) | 3840u,
    };

    uint64_t cases = 0;
    for (uint32_t fam = 0u; fam <= 1u; fam++) {
        uint32_t target_fr = (fam == 0u) ? 0u : 2u;
        for (size_t ri = 0; ri < sizeof(regs) / sizeof(regs[0]); ri++) {
            uint32_t reg = regs[ri];
            uint32_t m = exp_mode[ri];
            for (uint32_t comb = 0u; comb <= 14u; comb++) {
                uint32_t swh = stock_wh_ref(comb);
                for (uint32_t fr = 0u; fr <= 11u; fr++) {
                    for (uint32_t sq = 0u; sq <= 2u; sq++) {
                        int active = (m != 0u) && (sq == 0u) && (fr == target_fr);
                        for (uint32_t is_sub = 0u; is_sub <= 1u; is_sub++) {
                            uint32_t want = swh;
                            if (swh != 0u && active && is_sub == 0u) {
                                if (is_4k_comb(comb)) want = main_wh[m];
                                else if ((m == 1u || m == 2u) && is_hd_og_comb(comb)) want = (1280u << 16) | 1920u;
                            }
                            uint32_t got = og_resolve_enc_packed_multi(comb, fr, is_sub, sq, fam, reg);
                            CHECK(got == want);
                            cases++;
                        }
                        /* MP4TrackMerge check across representative bitrates */
                        const uint32_t brs[] = { 0u, 2u, 5u, 6u, 12u, 25u, 26u, 28u, 30u, 31u };
                        for (size_t bi = 0; bi < sizeof(brs) / sizeof(brs[0]); bi++) {
                            uint32_t br = brs[bi];
                            uint32_t want_tr = 0u;
                            if (active) {
                                if (is_4k_comb(comb)) want_tr = main_wh[m];
                                else if (m == 1u || m == 2u) {
                                    if (comb == 3u || comb == 10u) want_tr = (1280u << 16) | 1920u;
                                    else if (comb == 1u && !is_proxy_br(br)) want_tr = (1280u << 16) | 1920u;
                                }
                            }
                            CHECK(og_resolve_track_packed_multi(comb, fr, br, sq, fam, reg) == want_tr);
                            cases++;
                        }
                        /* HEVC elst gate check: ONLY >4K proxy modes (2, 3, 4) zero elst; Mode 1 & Mode 5 keep stock! */
                        for (uint32_t sv = 0u; sv <= 2u; sv++) {
                            uint32_t want_elst = ((m >= 2u && m <= 4u) && sq == 0u && fr == target_fr &&
                                                  (comb == 5u || comb == 7u)) ? 0u : sv;
                            CHECK(og_resolve_elst_multi(sv, comb, fr, sq, fam, reg) == want_elst);
                            cases++;
                        }
                    }
                }
            }
        }
    }

    /* Direct struct write test for og_apply_enc_open_param_multi */
    uint8_t enc_out[0x80], in_param[0x800];
    memset(enc_out, 0x55, sizeof(enc_out));
    memset(in_param, 0, sizeof(in_param));
    uint32_t fr0 = 0u;
    memcpy(in_param + 0x770, &fr0, 4);
    og_apply_enc_open_param_multi(enc_out, in_param, 5u, 0x770u, 0u, 0u, 0u, 0x4f470003u);
    CHECK(*(uint16_t *)(enc_out + 0x68) == 6912u && *(uint16_t *)(enc_out + 0x6a) == 2880u);
    og_apply_enc_open_param_multi(enc_out, in_param, 5u, 0x770u, 0u, 0u, 0u, 0x4f470004u);
    CHECK(*(uint16_t *)(enc_out + 0x68) == 5760u && *(uint16_t *)(enc_out + 0x6a) == 2400u);
    og_apply_enc_open_param_multi(enc_out, in_param, 5u, 0x770u, 0u, 0u, 0u, 0x4f470005u);
    CHECK(*(uint16_t *)(enc_out + 0x68) == 3840u && *(uint16_t *)(enc_out + 0x6a) == 1600u);
    og_apply_enc_open_param_multi(enc_out, in_param, 3u, 0x770u, 0u, 0u, 0u, 0x4f470005u);
    CHECK(*(uint16_t *)(enc_out + 0x68) == 1920u && *(uint16_t *)(enc_out + 0x6a) == 1080u);
    og_apply_enc_open_param_multi(enc_out, in_param, 5u, 0x770u, 0u, 0u, 0u, 0x4f470000u);
    CHECK(*(uint16_t *)(enc_out + 0x68) == 3840u && *(uint16_t *)(enc_out + 0x6a) == 2160u);
    /* comb 13 (g_videoParamComb[13]: 7680x4320 stock 8K) */
    og_apply_enc_open_param_multi(enc_out, in_param, 13u, 0x770u, 0u, 0u, 0u, 0x4f470002u);
    CHECK(*(uint16_t *)(enc_out + 0x68) == 7680u && *(uint16_t *)(enc_out + 0x6a) == 4320u);
    /* Invalid comb leaves enc_out untouched */
    memset(enc_out, 0xaa, sizeof(enc_out));
    og_apply_enc_open_param_multi(enc_out, in_param, 99u, 0x770u, 0u, 0u, 0u, 0x4f470002u);
    CHECK(enc_out[0x68] == 0xaa && enc_out[0x6a] == 0xaa);

    printf("test_og_multi_resolver_v1: ALL %llu CASES PASSED!\n", (unsigned long long)cases);
    return 0;
}
