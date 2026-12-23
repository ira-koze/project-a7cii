/*
 * test_og_allfps_file_v1.c — Exhaustive Host (x86_64) & WSL2 QEMU AArch64 unit test
 * for Wave 30 Unified All-FPS Open Gate libmpr.so Resolver (og_allfps_file_resolver.c).
 *
 * Tests EVERY combination of:
 *   comb (0..15) x fr (0..12) x is_sub (0..1) x sq_mode (0..7) x br_enum (0..35)
 * plus afps_apply_enc_open_param() memory writes for both MAIN (0x770) and SUB (0x78c).
 */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define HOST_TEST 1
#include "../src/og_allfps_file_resolver.c"

static int ref_is_proxy_br(uint32_t br) {
    return (br == 2u) || (br == 6u) || (br >= 26u && br <= 30u);
}

static int ref_is_4k_comb(uint32_t c) {
    return (c == 0u || c == 2u || c == 5u || c == 7u || c == 9u);
}

static int ref_is_hd_main_comb(uint32_t c, uint32_t br) {
    return (c == 3u || c == 10u || (c == 1u && !ref_is_proxy_br(br)));
}

static uint32_t ref_stock_wh(uint32_t c) {
    switch (c) {
        case 0: case 2: case 5: case 7: case 9: return (2160u << 16) | 3840u;
        case 1: case 3: case 6: case 8: case 10: return (1080u << 16) | 1920u;
        case 4: case 13: return (4320u << 16) | 7680u;
        case 11: return (720u << 16) | 1280u;
        case 12: return (2160u << 16) | 4096u;
        default: return 0u;
    }
}

static uint32_t ref_track(uint32_t comb, uint32_t fr, uint32_t br, uint32_t sq) {
    if (sq != 0u) return 0u;
    if (ref_is_4k_comb(comb) && (fr == 0u || fr == 2u || fr == 3u || fr == 5u || fr == 7u)) {
        return (2560u << 16) | 3840u;
    }
    if (ref_is_hd_main_comb(comb, br) && (fr == 8u || fr == 9u)) {
        return (1280u << 16) | 1920u;
    }
    return 0u;
}

int main(void) {
    uint64_t track_checks = 0, enc_checks = 0, og4k_hits = 0, oghd_hits = 0;

    for (uint32_t comb = 0; comb <= 15u; comb++) {
        for (uint32_t fr = 0; fr <= 12u; fr++) {
            for (uint32_t sq = 0; sq <= 7u; sq++) {
                for (uint32_t br = 0; br <= 35u; br++) {
                    uint32_t got = afps_resolve_track_packed(comb, fr, br, sq);
                    uint32_t exp = ref_track(comb, fr, br, sq);
                    if (got != exp) {
                        fprintf(stderr, "FAIL track(comb=%u, fr=%u, br=%u, sq=%u): got=0x%08x exp=0x%08x\n",
                                comb, fr, br, sq, got, exp);
                        return 1;
                    }
                    if (got == ((2560u << 16) | 3840u)) og4k_hits++;
                    if (got == ((1280u << 16) | 1920u)) oghd_hits++;
                    track_checks++;
                }
                for (uint32_t is_sub = 0; is_sub <= 1u; is_sub++) {
                    uint32_t got = afps_resolve_enc_packed(comb, fr, is_sub, sq);
                    uint32_t st  = ref_stock_wh(comb);
                    uint32_t ov  = (st && !is_sub) ? ref_track(comb, fr, 0u, sq) : 0u;
                    uint32_t exp = ov ? ov : st;
                    if (got != exp) {
                        fprintf(stderr, "FAIL enc(comb=%u, fr=%u, sub=%u, sq=%u): got=0x%08x exp=0x%08x\n",
                                comb, fr, is_sub, sq, got, exp);
                        return 1;
                    }
                    enc_checks++;
                }
            }
        }
    }

    /* Verify afps_apply_enc_open_param() writes exact u16 W/H at enc_out+0x68/+0x6a */
    uint8_t enc_out[0x80];
    uint8_t in_param[0x800];
    const uint32_t fr_list_4k[] = {0u, 2u, 3u, 5u, 7u};
    for (size_t i = 0; i < sizeof(fr_list_4k) / sizeof(fr_list_4k[0]); i++) {
        memset(enc_out, 0xAA, sizeof(enc_out));
        memset(in_param, 0, sizeof(in_param));
        *(uint32_t *)(in_param + 0x770) = fr_list_4k[i];
        afps_apply_enc_open_param(enc_out, in_param, 0u, 0x770u, 0u, 0u);
        uint16_t w = *(uint16_t *)(enc_out + 0x68);
        uint16_t h = *(uint16_t *)(enc_out + 0x6a);
        if (w != 3840u || h != 2560u) {
            fprintf(stderr, "FAIL apply_enc 4K main fr=%u -> %ux%u\n", fr_list_4k[i], w, h);
            return 1;
        }
        /* SUB/Proxy stream MUST stay stock 3840x2160 */
        memset(enc_out, 0xAA, sizeof(enc_out));
        *(uint32_t *)(in_param + 0x78c) = fr_list_4k[i];
        afps_apply_enc_open_param(enc_out, in_param, 0u, 0x78cu, 1u, 0u);
        w = *(uint16_t *)(enc_out + 0x68);
        h = *(uint16_t *)(enc_out + 0x6a);
        if (w != 3840u || h != 2160u) {
            fprintf(stderr, "FAIL apply_enc 4K sub fr=%u -> %ux%u\n", fr_list_4k[i], w, h);
            return 1;
        }
    }

    /* 4K 100p (fr=8) & 119.88p (fr=9) MUST stay 100% stock 3840x2160 (0 paid 4K120p license!) */
    for (uint32_t fr = 8u; fr <= 9u; fr++) {
        memset(enc_out, 0xAA, sizeof(enc_out));
        memset(in_param, 0, sizeof(in_param));
        *(uint32_t *)(in_param + 0x770) = fr;
        afps_apply_enc_open_param(enc_out, in_param, 0u, 0x770u, 0u, 0u);
        if (*(uint16_t *)(enc_out + 0x68) != 3840u || *(uint16_t *)(enc_out + 0x6a) != 2160u) {
            fprintf(stderr, "FAIL 4K fr=%u must stay stock!\n", fr);
            return 1;
        }
        /* FREE XAVC S HD 100p/119.88p MUST become 1920x1280 */
        afps_apply_enc_open_param(enc_out, in_param, 3u, 0x770u, 0u, 0u);
        if (*(uint16_t *)(enc_out + 0x68) != 1920u || *(uint16_t *)(enc_out + 0x6a) != 1280u) {
            fprintf(stderr, "FAIL HD fr=%u must be 1920x1280!\n", fr);
            return 1;
        }
    }

    printf("PASS test_og_allfps_file_v1: track_checks=%llu enc_checks=%llu og4k_hits=%llu oghd_hits=%llu\n",
           (unsigned long long)track_checks, (unsigned long long)enc_checks,
           (unsigned long long)og4k_hits, (unsigned long long)oghd_hits);
    return 0;
}
