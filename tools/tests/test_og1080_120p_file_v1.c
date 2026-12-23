/*
 * test_og1080_120p_file_v1.c — Exhaustive Host + WSL2 QEMU AArch64 Unit Tests for og1080_120p_file_resolver.c
 * Verifies 100% of (comb 0..15, fr 0..13, br_enum 0..32, sq_mode 0..3, is_sub 0..1) combinations!
 * Wave 29 Fix: fr == 8 (100.000p PAL) and fr == 9 (119.880p NTSC) ONLY; fr == 10 (200p) & 11 (239.76p) MUST stay stock!
 */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(cond) do { if (!(cond)) { fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); exit(1); } } while (0)

uint32_t og12_resolve_track_packed(uint32_t case_id, uint32_t fr, uint32_t br_enum, uint32_t sq_mode);
uint32_t og12_resolve_enc_packed(uint32_t comb, uint32_t fr, uint32_t is_sub, uint32_t sq_mode);
void og12_apply_enc_open_param(uint8_t *enc_out, const uint8_t *in_param, uint32_t comb,
                               uint32_t fr_offset, uint32_t is_sub, uint32_t sq_mode);

static int is_proxy_br(uint32_t br) {
    return (br == 2u) || (br == 6u) || (br >= 26u && br <= 30u);
}

static uint32_t ref_stock_wh(uint32_t comb) {
    switch (comb) {
        case 0: case 2: case 5: case 7: case 9: return (2160u << 16) | 3840u;
        case 1: case 3: case 6: case 8: case 10: return (1080u << 16) | 1920u;
        case 4: case 13: return (4320u << 16) | 7680u;
        case 11: return (720u << 16) | 1280u;
        case 12: return (2160u << 16) | 4096u;
        default: return 0u;
    }
}

int main(void) {
    unsigned track_checks = 0, enc_checks = 0;

    for (uint32_t cid = 0; cid <= 15; cid++) {
        for (uint32_t fr = 0; fr <= 13; fr++) {
            for (uint32_t br = 0; br <= 32; br++) {
                for (uint32_t sq = 0; sq <= 3; sq++) {
                    uint32_t got = og12_resolve_track_packed(cid, fr, br, sq);
                    int want_hit = (sq == 0u) && (fr == 8u || fr == 9u) &&
                                   (cid == 3u || cid == 10u || (cid == 1u && !is_proxy_br(br)));
                    uint32_t exp = want_hit ? ((1280u << 16) | 1920u) : 0u;
                    CHECK(got == exp);
                    track_checks++;
                }
            }
        }
    }

    for (uint32_t comb = 0; comb <= 15; comb++) {
        for (uint32_t fr = 0; fr <= 13; fr++) {
            for (uint32_t sub = 0; sub <= 1; sub++) {
                for (uint32_t sq = 0; sq <= 3; sq++) {
                    uint32_t got = og12_resolve_enc_packed(comb, fr, sub, sq);
                    uint32_t exp = ref_stock_wh(comb);
                    if (exp != 0u && sub == 0u && sq == 0u && (fr == 8u || fr == 9u) &&
                        (comb == 1u || comb == 3u || comb == 10u)) {
                        exp = (1280u << 16) | 1920u;
                    }
                    CHECK(got == exp);

                    uint8_t enc_out[0x80], in_param[0x800];
                    memset(enc_out, 0xA5, sizeof(enc_out));
                    memset(in_param, 0, sizeof(in_param));
                    uint32_t fr_off = sub ? 0x78cu : 0x770u;
                    memcpy(in_param + fr_off, &fr, sizeof(fr));
                    og12_apply_enc_open_param(enc_out, in_param, comb, fr_off, sub, sq);
                    if (exp != 0u) {
                        uint16_t w = 0, h = 0;
                        memcpy(&w, enc_out + 0x68, 2);
                        memcpy(&h, enc_out + 0x6a, 2);
                        CHECK(w == (exp & 0xffffu) && h == (exp >> 16));
                    } else {
                        CHECK(enc_out[0x68] == 0xA5 && enc_out[0x6b] == 0xA5);
                    }
                    enc_checks++;
                }
            }
        }
    }

    /* Explicit regression assertions for Wave 29 libmpr DefStruct::FrameRate fix */
    CHECK(og12_resolve_track_packed(3u, 8u,  0u, 0u) == ((1280u << 16) | 1920u)); /* 100p PAL */
    CHECK(og12_resolve_track_packed(3u, 9u,  0u, 0u) == ((1280u << 16) | 1920u)); /* 119.88p NTSC */
    CHECK(og12_resolve_track_packed(3u, 10u, 0u, 0u) == 0u);                      /* 200p MUST stay stock */
    CHECK(og12_resolve_track_packed(3u, 11u, 0u, 0u) == 0u);                      /* 239.76p MUST stay stock */

    printf("test_og1080_120p_file_v1: PASS (%u track checks, %u enc checks, fr=8/9 verified, 0 errors)\n",
           track_checks, enc_checks);
    return 0;
}
