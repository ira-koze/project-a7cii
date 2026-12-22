/*
 * test_mode_a_and_w15_og.c — Exhaustive host C unit test (Wave 15.1 Fix)
 */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "cp_stock880_lzss.h"

#define CHECK(c) do { if (!(c)) { fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); exit(1); } } while (0)

extern uint32_t hf_resolve_track_packed(uint32_t case_id, uint32_t fr, uint32_t sq_mode, uint32_t target_h);
extern uint32_t hf_resolve_enc_packed(uint32_t comb, uint32_t fr, uint32_t is_sub, uint32_t sq_mode, uint32_t target_h);
extern void hf_apply_enc_open_param(uint8_t *enc_out, const uint8_t *in_param, uint32_t comb,
                                    uint32_t fr_offset, uint32_t is_sub, uint32_t sq_mode, uint32_t target_h);

extern uint32_t og_resolve_track_packed_w15(uint32_t case_id, uint32_t fr, uint32_t br_enum,
                                            uint32_t sq_mode, uint32_t family, uint64_t regs_packed);
extern uint32_t og_resolve_enc_packed_w15(uint32_t comb, uint32_t fr, uint32_t is_sub,
                                          uint32_t sq_mode, uint32_t family, uint64_t regs_packed);
extern void og_apply_enc_open_param_w15(uint8_t *enc_out, const uint8_t *in_param, uint32_t comb,
                                        uint32_t fr_offset, uint32_t is_sub, uint32_t sq_mode,
                                        uint32_t family, uint64_t regs_packed);
extern uint32_t og_resolve_elst_w15(uint32_t stock_val, uint32_t comb, uint32_t fr,
                                    uint32_t sq_mode, uint32_t family, uint32_t mode_reg);

uint8_t host_dst_buf[6004];
const uint8_t *host_lzss_src = cp_stock880_lzss;
extern uint32_t cp_split880_w15_entry(const uint8_t *req, uint32_t mode_id);

static int is_4k(uint32_t c) { return c == 0u || c == 2u || c == 5u || c == 7u || c == 9u; }
static uint64_t pk_regs(uint32_t og, uint32_t ff) { return ((uint64_t)ff << 32) | (uint64_t)og; }

int main(int argc, char **argv) {
    CHECK(argc == 2);

    /* 1. Exhaustive standalone Mode A (1600) & Mode C 3:2 (2560) matrix */
    const uint32_t hs[2] = { 1600u, 2560u };
    for (int hi = 0; hi < 2; hi++) {
        uint32_t th = hs[hi];
        for (uint32_t c = 0; c <= 14; c++) {
            for (uint32_t fr = 0; fr <= 11; fr++) {
                for (uint32_t sq = 0; sq <= 2; sq++) {
                    uint32_t got = hf_resolve_track_packed(c, fr, sq, th);
                    uint32_t want = (sq == 0 && (fr == 5 || fr == 7) && is_4k(c)) ? ((th << 16) | 3840u) : 0u;
                    CHECK(got == want);
                    for (uint32_t sub = 0; sub <= 1; sub++) {
                        uint32_t eg = hf_resolve_enc_packed(c, fr, sub, sq, th);
                        if (sub == 1 && is_4k(c)) CHECK(eg == ((2160u << 16) | 3840u));
                        if (sub == 0 && sq == 0 && (fr == 5 || fr == 7) && is_4k(c)) CHECK(eg == ((th << 16) | 3840u));
                    }
                }
            }
        }
        uint8_t enc_out[0x80], in_p[0x800];
        memset(enc_out, 0, sizeof(enc_out));
        memset(in_p, 0, sizeof(in_p));
        *(uint32_t *)(in_p + 0x770) = 7u;
        hf_apply_enc_open_param(enc_out, in_p, 5u, 0x770u, 0u, 0u, th);
        CHECK(*(uint16_t *)(enc_out + 0x68) == 3840u);
        CHECK(*(uint16_t *)(enc_out + 0x6a) == (uint16_t)th);
        memset(enc_out, 0, sizeof(enc_out));
        *(uint32_t *)(in_p + 0x78c) = 7u;
        hf_apply_enc_open_param(enc_out, in_p, 1u, 0x78cu, 1u, 0u, th);
        CHECK(*(uint16_t *)(enc_out + 0x68) == 1920u);
        CHECK(*(uint16_t *)(enc_out + 0x6a) == 1080u);
    }

    /* 2. Exhaustive Wave 15.1 Unified og_multi_resolver_w15 matrix */
    const uint32_t og_regs[] = { 0u, 0x4f470000u, 0x4f470001u, 0x4f470002u, 0x4f470003u, 0x4f470004u, 0x4f470005u, 0xdeadbeefu };
    const uint32_t ff_regs[] = { 0u, 0x46460000u, 0x46460001u, 0x46460002u, 0x46460003u, 0x12345678u };
    for (uint32_t fam = 0; fam <= 1; fam++) {
        uint32_t base_fr = fam == 0 ? 0u : 2u;
        uint32_t hf_fr   = fam == 0 ? 7u : 5u; /* libmpr ConvertFrameRateForCodec 0x2c3b78: 7=59.94p, 5=50p */
        for (size_t oi = 0; oi < sizeof(og_regs)/4; oi++) {
            for (size_t fi = 0; fi < sizeof(ff_regs)/4; fi++) {
                uint32_t ogr = og_regs[oi], ffr = ff_regs[fi];
                uint64_t pk = pk_regs(ogr, ffr);
                /* Wave 15.1: 50p/60p stays stock 2160 across ALL OG modes 0..5 unless ff60p_reg == 3:2 or 2.4:1! */
                uint32_t g_hf = og_resolve_track_packed_w15(5u, hf_fr, 10u, 0u, fam, pk);
                uint32_t w_hf = 0u;
                if (ffr == 0x46460002u) w_hf = (2560u << 16) | 3840u;
                else if (ffr == 0x46460003u) w_hf = (1600u << 16) | 3840u;
                CHECK(g_hf == w_hf);
                CHECK(og_resolve_track_packed_w15(5u, hf_fr, 10u, 1u, fam, pk) == 0u);
                CHECK(og_resolve_track_packed_w15(5u, hf_fr, 10u, 2u, fam, pk) == 0u);
                CHECK(og_resolve_track_packed_w15(1u, hf_fr, 6u, 0u, fam, pk) == 0u);
                CHECK(og_resolve_elst_w15(0x1234u, 5u, hf_fr, 0u, fam, ogr) == 0x1234u);
                uint32_t g_base = og_resolve_track_packed_w15(5u, base_fr, 10u, 0u, fam, pk);
                if (ogr == 0u || ogr == 0x4f470001u) CHECK(g_base == ((2560u << 16) | 3840u));
                else if (ogr == 0x4f470002u) CHECK(g_base == ((3840u << 16) | 5760u));
                else if (ogr == 0x4f470003u) CHECK(g_base == ((2880u << 16) | 6912u));
                else if (ogr == 0x4f470004u) CHECK(g_base == ((2400u << 16) | 5760u));
                else if (ogr == 0x4f470005u) CHECK(g_base == ((1600u << 16) | 3840u));
                else CHECK(g_base == 0u);
                /* Cross-family and interlaced frame rates (fr=4 50i, fr=6 59.94i) MUST return 0! */
                CHECK(og_resolve_track_packed_w15(5u, fam == 0 ? 5u : 7u, 10u, 0u, fam, pk) == 0u);
                CHECK(og_resolve_track_packed_w15(5u, 6u, 10u, 0u, fam, pk) == 0u);
                CHECK(og_resolve_track_packed_w15(5u, 4u, 10u, 0u, fam, pk) == 0u);
            }
        }
    }

    /* 3. Verify cp_split880_w15_stub bit-exact decompression */
    FILE *f = fopen(argv[1], "rb");
    CHECK(f != NULL);
    static uint8_t want_lr[6000];
    CHECK(fseek(f, 0x00d57c18 - 0x00108000, SEEK_SET) == 0);
    CHECK(fread(want_lr, 1, 6000, f) == 6000);
    fclose(f);

    memset(host_dst_buf, 0, sizeof(host_dst_buf));
    uint8_t req[16];
    memset(req, 0, sizeof(req));
    *(uint32_t *)(req + 8) = 0x0eu;
    CHECK(cp_split880_w15_entry(req, 0x0820u) == 0u);
    CHECK(cp_split880_w15_entry(req, 0x0880u) == 0x00114000u);
    *(uint32_t *)(req + 8) = 0x1au;
    CHECK(cp_split880_w15_entry(req, 0x0880u) == 0x00114bb8u);
    CHECK(*(uint32_t *)&host_dst_buf[6000] == 0x53544f4bu);
    CHECK(memcmp(host_dst_buf, want_lr, 6000) == 0);

    printf("ALL WAVE 15.1 HOST TESTS PASSED: ModeA(1600) + ModeC_OG32(2560) + og_multi_w15(NTSC+PAL stock 60p/50p!) + cp_split880_w15!\n");
    return 0;
}
