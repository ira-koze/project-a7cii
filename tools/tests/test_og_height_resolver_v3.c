/*
 * test_og_height_resolver_v3.c — Exhaustive host unit tests for og_height_resolver_v3.c
 * Verifies: case_id==0 (XAVC S 4K 8-bit 4:2:0), S&Q (sq_mode==1) & Time-Lapse (sq_mode==2)
 * stay 100% stock, Proxy & sub-stream stay 100% stock, and Normal 24p/25p Dual-Res works.
 */
#include <stdio.h>
#include <stdint.h>
#include <string.h>

extern uint32_t og_resolve_enc_packed_v3(uint32_t comb, uint32_t fr, uint32_t is_sub,
                                         uint32_t sq_mode, uint32_t family);
extern void og_apply_enc_open_param_v3(uint8_t *enc_out, const uint8_t *in_param, uint32_t comb,
                                       uint32_t fr_offset, uint32_t is_sub, uint32_t sq_mode,
                                       uint32_t family);
extern uint32_t og_resolve_track_packed_v3(uint32_t case_id, uint32_t fr, uint32_t br_enum,
                                           uint32_t sq_mode, uint32_t family);

static int fails = 0;
#define CHK(c, ...) do { if (!(c)) { fprintf(stderr, "FAIL: " __VA_ARGS__); fprintf(stderr, "\n"); fails++; } } while (0)

static int is_proxy_br(uint32_t br) {
    return (br == 2u) || (br == 6u) || (br >= 26u && br <= 30u);
}

static uint32_t stock_wh(uint32_t comb) {
    if (comb == 0u || comb == 2u || comb == 5u || comb == 7u || comb == 9u) return (2160u << 16) | 3840u;
    if (comb == 1u || comb == 3u || comb == 6u || comb == 8u || comb == 10u) return (1080u << 16) | 1920u;
    if (comb == 4u) return (4320u << 16) | 7680u;
    if (comb == 11u) return (720u << 16) | 1280u;
    if (comb == 12u) return (2160u << 16) | 4096u;
    return 0u;
}

int main(void) {
    int total = 0;

    /* 1. Exhaustive SetEncOpenParam / SetEncOpenParam2 matrix */
    for (uint32_t fam = 0; fam <= 2; fam++) {
        uint32_t target_fr = (fam == 0u) ? 0u : (fam == 1u) ? 2u : 99u;
        for (uint32_t sq = 0; sq <= 3; sq++) {
            for (uint32_t is_sub = 0; is_sub <= 1; is_sub++) {
                for (uint32_t comb = 0; comb <= 15; comb++) {
                    for (uint32_t fr = 0; fr <= 12; fr++) {
                        uint32_t got = og_resolve_enc_packed_v3(comb, fr, is_sub, sq, fam);
                        uint32_t exp = stock_wh(comb);
                        if (exp != 0u && is_sub == 0u && sq == 0u && fr == target_fr) {
                            if (comb == 0u || comb == 2u || comb == 5u || comb == 7u || comb == 9u) {
                                exp = (2560u << 16) | 3840u;
                            } else if (comb == 1u || comb == 3u || comb == 10u) {
                                exp = (1280u << 16) | 1920u;
                            }
                        }
                        CHK(got == exp, "enc fam=%u sq=%u sub=%u comb=%u fr=%u: got 0x%08x exp 0x%08x",
                            fam, sq, is_sub, comb, fr, got, exp);
                        total++;
                    }
                }
            }
        }
    }

    /* 2. Exhaustive MP4TrackMerge matrix (explicitly including case_id == 0!) */
    for (uint32_t fam = 0; fam <= 2; fam++) {
        uint32_t target_fr = (fam == 0u) ? 0u : (fam == 1u) ? 2u : 99u;
        for (uint32_t sq = 0; sq <= 3; sq++) {
            for (uint32_t cid = 0; cid <= 15; cid++) {
                for (uint32_t fr = 0; fr <= 12; fr++) {
                    for (uint32_t br = 0; br <= 55; br++) {
                        uint32_t got = og_resolve_track_packed_v3(cid, fr, br, sq, fam);
                        uint32_t exp = 0u;
                        if (sq == 0u && fr == target_fr) {
                            if (cid == 0u || cid == 2u || cid == 5u || cid == 7u || cid == 9u) {
                                exp = (2560u << 16) | 3840u;
                            } else if (cid == 3u || cid == 10u || (cid == 1u && !is_proxy_br(br))) {
                                exp = (1280u << 16) | 1920u;
                            }
                        }
                        CHK(got == exp, "track fam=%u sq=%u cid=%u fr=%u br=%u: got 0x%08x exp 0x%08x",
                            fam, sq, cid, fr, br, got, exp);
                        total++;
                    }
                }
            }
        }
    }

    /* 3. Verify og_apply_enc_open_param_v3 struct writes (NTSC normal 4K 8-bit vs S&Q 4K) */
    uint8_t enc_out[0x80], in_param[0x800];
    memset(enc_out, 0, sizeof(enc_out));
    memset(in_param, 0, sizeof(in_param));
    *(uint32_t *)(in_param + 0x770) = 0u; /* NTSC 23.98p */
    og_apply_enc_open_param_v3(enc_out, in_param, 0u, 0x770u, 0u, 0u, 0u);
    CHK(*(uint16_t *)(enc_out + 0x68) == 3840u && *(uint16_t *)(enc_out + 0x6a) == 2560u, "normal 4K 8-bit apply failed");
    og_apply_enc_open_param_v3(enc_out, in_param, 0u, 0x770u, 0u, 1u, 0u);
    CHK(*(uint16_t *)(enc_out + 0x68) == 3840u && *(uint16_t *)(enc_out + 0x6a) == 2160u, "S&Q 4K must stay 3840x2160");
    og_apply_enc_open_param_v3(enc_out, in_param, 0u, 0x770u, 0u, 2u, 0u);
    CHK(*(uint16_t *)(enc_out + 0x68) == 3840u && *(uint16_t *)(enc_out + 0x6a) == 2160u, "Time-Lapse 4K must stay 3840x2160");
    total += 3;

    if (fails) {
        fprintf(stderr, "FAILED %d assertions\n", fails);
        return 1;
    }
    printf("ALL 4K DUAL-RES v3 HOST TESTS PASSED! (%d checks; case_id==0 + S&Q/TL + Proxy verified)\n", total);
    return 0;
}
