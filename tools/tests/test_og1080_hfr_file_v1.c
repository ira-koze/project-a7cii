/* Host + WSL2 QEMU AArch64 unit test for og1080_hfr_file_resolver.c
 * Wave 29 Fix: 50p PAL (fr=5) / 59.94p NTSC (fr=7) / 100p PAL (fr=8) -> 1920x1280;
 * 119.88p NTSC (fr=9), 200p/240p (fr=10/11), 4K, S&Q & Proxy strictly untouched! */
#include <stdint.h>
#include <stdio.h>
#include <string.h>

extern uint32_t og10_resolve_track_packed(uint32_t case_id, uint32_t fr, uint32_t br_enum, uint32_t sq_mode);
extern uint32_t og10_resolve_enc_packed(uint32_t comb, uint32_t fr, uint32_t is_sub, uint32_t sq_mode);
extern void og10_apply_enc_open_param(uint8_t *enc_out, const uint8_t *in_param, uint32_t comb,
                                      uint32_t fr_offset, uint32_t is_sub, uint32_t sq_mode);

static uint32_t pk(uint32_t w, uint32_t h) { return (h << 16) | w; }

#define CHECK(cond) do { \
    if (!(cond)) { \
        fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
        return 1; \
    } \
    checks++; \
} while (0)

int main(void) {
    /* 1. Active HD main combs (1 non-proxy, 3, 10) at fr in {5 (50p PAL), 7 (59.94p NTSC), 8 (100p PAL)}, sq=0 -> 1920x1280! */
    const uint32_t active_frs[] = {5u, 7u, 8u};
    const uint32_t stock_frs[]  = {0u, 1u, 2u, 3u, 4u, 6u, 9u, 10u, 11u, 12u}; /* 9 = 119.88p NTSC, 10 = 200p MUST stay stock! */
    const uint32_t hd_combs[]   = {1u, 3u, 10u};
    const uint32_t proxy_brs[]  = {2u, 6u, 26u, 27u, 28u, 29u, 30u};
    const uint32_t main_brs[]   = {0u, 1u, 3u, 5u, 10u, 25u, 31u};
    const uint32_t fk_combs[]   = {0u, 2u, 5u, 7u, 9u};
    int checks = 0;

    for (unsigned fi = 0; fi < 3u; fi++) {
        uint32_t fr = active_frs[fi];
        for (unsigned ci = 0; ci < 3u; ci++) {
            uint32_t comb = hd_combs[ci];
            for (unsigned bi = 0; bi < 7u; bi++) {
                CHECK(og10_resolve_track_packed(comb, fr, main_brs[bi], 0u) == pk(1920u, 1280u));
                /* S&Q must stay stock! */
                CHECK(og10_resolve_track_packed(comb, fr, main_brs[bi], 1u) == 0u);
                CHECK(og10_resolve_track_packed(comb, fr, main_brs[bi], 2u) == 0u);
            }
            /* Enc open param main vs sub */
            CHECK(og10_resolve_enc_packed(comb, fr, 0u, 0u) == pk(1920u, 1280u));
            CHECK(og10_resolve_enc_packed(comb, fr, 1u, 0u) == pk(1920u, 1080u));
            CHECK(og10_resolve_enc_packed(comb, fr, 0u, 1u) == pk(1920u, 1080u));
        }
        /* Proxy comb=1 with proxy br_enum MUST stay stock! */
        for (unsigned pi = 0; pi < 7u; pi++) {
            CHECK(og10_resolve_track_packed(1u, fr, proxy_brs[pi], 0u) == 0u);
        }
        /* 4K combs MUST stay stock! */
        for (unsigned ki = 0; ki < 5u; ki++) {
            CHECK(og10_resolve_track_packed(fk_combs[ki], fr, 0u, 0u) == 0u);
            CHECK(og10_resolve_enc_packed(fk_combs[ki], fr, 0u, 0u) == pk(3840u, 2160u));
        }
    }

    /* 2. All non-target frame rates (INCLUDING fr == 9 119.88p NTSC & fr == 10 200p!) MUST stay 100% stock! */
    for (unsigned fi = 0; fi < 10u; fi++) {
        uint32_t fr = stock_frs[fi];
        for (unsigned ci = 0; ci < 3u; ci++) {
            CHECK(og10_resolve_track_packed(hd_combs[ci], fr, 0u, 0u) == 0u);
            CHECK(og10_resolve_enc_packed(hd_combs[ci], fr, 0u, 0u) == pk(1920u, 1080u));
        }
    }

    /* 3. End-to-end og10_apply_enc_open_param struct writes (0x770 main / 0x78c sub) */
    uint8_t enc_out[0x80], in_param[0x800];
    memset(enc_out, 0, sizeof(enc_out));
    memset(in_param, 0, sizeof(in_param));
    *(uint32_t *)(in_param + 0x770) = 8u; /* 100p PAL -> 1920x1280 */
    og10_apply_enc_open_param(enc_out, in_param, 3u, 0x770u, 0u, 0u);
    CHECK(*(uint16_t *)(enc_out + 0x68) == 1920u && *(uint16_t *)(enc_out + 0x6a) == 1280u);

    *(uint32_t *)(in_param + 0x770) = 9u; /* 119.88p NTSC -> MUST stay 1920x1080! */
    og10_apply_enc_open_param(enc_out, in_param, 3u, 0x770u, 0u, 0u);
    CHECK(*(uint16_t *)(enc_out + 0x68) == 1920u && *(uint16_t *)(enc_out + 0x6a) == 1080u);

    *(uint32_t *)(in_param + 0x770) = 10u; /* 200p -> MUST stay 1920x1080! */
    og10_apply_enc_open_param(enc_out, in_param, 3u, 0x770u, 0u, 0u);
    CHECK(*(uint16_t *)(enc_out + 0x68) == 1920u && *(uint16_t *)(enc_out + 0x6a) == 1080u);

    *(uint32_t *)(in_param + 0x78c) = 8u; /* Sub/Proxy stream @ 100p PAL -> MUST stay 1920x1080! */
    og10_apply_enc_open_param(enc_out, in_param, 1u, 0x78cu, 1u, 0u);
    CHECK(*(uint16_t *)(enc_out + 0x68) == 1920u && *(uint16_t *)(enc_out + 0x6a) == 1080u);

    printf("og1080_hfr_file_resolver host tests: %d/%d PASS (50p[5]/59.94p[7]/100p PAL[8] -> 1920x1280; 119.88p NTSC[9] & 200p[10] & S&Q & Proxy & 4K stock)\n", checks, checks);
    return 0;
}
