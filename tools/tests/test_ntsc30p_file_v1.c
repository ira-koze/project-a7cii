/*
 * test_ntsc30p_file_v1.c — Exhaustive Host + WSL2 QEMU AArch64 Unit Tests for ntsc30p_file_resolver.c
 * Verifies 100% of (comb 0..15, fr 0..13, sq_mode 0..3, is_sub 0..1) for BOTH NTSC30P_TARGET_H=2560 & 1600!
 * Triggers STRICTLY ONLY on 4K main stream (comb in {0, 2, 5, 7, 9}), fr == 3 (29.970p NTSC), sq == 0, is_sub == 0!
 */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifndef NTSC30P_TARGET_H
#define NTSC30P_TARGET_H 2560u
#endif

#define CHECK(cond) do { if (!(cond)) { fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); exit(1); } } while (0)

uint32_t n30_resolve_track_packed(uint32_t case_id, uint32_t fr, uint32_t sq_mode);
uint32_t n30_resolve_enc_packed(uint32_t comb, uint32_t fr, uint32_t is_sub, uint32_t sq_mode);
void n30_apply_enc_open_param(uint8_t *enc_out, const uint8_t *in_param, uint32_t comb,
                              uint32_t fr_offset, uint32_t is_sub, uint32_t sq_mode);

static int ref_is_4k(uint32_t comb) {
    return (comb == 0u || comb == 2u || comb == 5u || comb == 7u || comb == 9u);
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
            for (uint32_t sq = 0; sq <= 3; sq++) {
                uint32_t got = n30_resolve_track_packed(cid, fr, sq);
                int want_hit = (sq == 0u) && (fr == 3u) && ref_is_4k(cid);
                uint32_t exp = want_hit ? ((((uint32_t)NTSC30P_TARGET_H) << 16) | 3840u) : 0u;
                CHECK(got == exp);
                track_checks++;
            }
        }
    }

    for (uint32_t comb = 0; comb <= 15; comb++) {
        for (uint32_t fr = 0; fr <= 13; fr++) {
            for (uint32_t sub = 0; sub <= 1; sub++) {
                for (uint32_t sq = 0; sq <= 3; sq++) {
                    uint32_t got = n30_resolve_enc_packed(comb, fr, sub, sq);
                    uint32_t exp = ref_stock_wh(comb);
                    if (exp != 0u && sub == 0u && sq == 0u && fr == 3u && ref_is_4k(comb)) {
                        exp = (((uint32_t)NTSC30P_TARGET_H) << 16) | 3840u;
                    }
                    CHECK(got == exp);

                    uint8_t enc_out[0x80], in_param[0x800];
                    memset(enc_out, 0xA5, sizeof(enc_out));
                    memset(in_param, 0, sizeof(in_param));
                    uint32_t fr_off = sub ? 0x78cu : 0x770u;
                    memcpy(in_param + fr_off, &fr, sizeof(fr));
                    n30_apply_enc_open_param(enc_out, in_param, comb, fr_off, sub, sq);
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

    /* Explicit isolation checks: 23.98p (fr=0), 25p PAL (fr=2), 50p (fr=5), 59.94p (fr=7), 100p (fr=8), 119.88p (fr=9) */
    CHECK(n30_resolve_track_packed(5u, 3u, 0u) == ((((uint32_t)NTSC30P_TARGET_H) << 16) | 3840u));
    CHECK(n30_resolve_track_packed(5u, 0u, 0u) == 0u);
    CHECK(n30_resolve_track_packed(5u, 2u, 0u) == 0u);
    CHECK(n30_resolve_track_packed(5u, 5u, 0u) == 0u);
    CHECK(n30_resolve_track_packed(5u, 7u, 0u) == 0u);
    CHECK(n30_resolve_track_packed(5u, 8u, 0u) == 0u);
    CHECK(n30_resolve_track_packed(5u, 9u, 0u) == 0u);

    printf("test_ntsc30p_file_v1 (H=%u): PASS (%u track checks, %u enc checks, fr=3 ONLY verified, 0 errors)\n",
           (unsigned)NTSC30P_TARGET_H, track_checks, enc_checks);
    return 0;
}
