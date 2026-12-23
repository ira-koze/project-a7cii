/* Host unit test for gate3_pal50_12b_file_resolver.c (PAL 50p 4K ONLY -> 3840x1600; NTSC 59.94p, 25p, HD, S&Q & Proxy untouched!) */
#include <stdint.h>
#include <stdio.h>
#include <string.h>

extern uint32_t g3p5_resolve_track_packed(uint32_t case_id, uint32_t fr, uint32_t sq_mode);
extern uint32_t g3p5_resolve_enc_packed(uint32_t comb, uint32_t fr, uint32_t is_sub, uint32_t sq_mode);
extern void g3p5_apply_enc_open_param(uint8_t *enc_out, const uint8_t *in_param, uint32_t comb,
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
    const uint32_t fk_combs[]  = {0u, 2u, 5u, 7u, 9u};
    const uint32_t hd_combs[]  = {1u, 3u, 6u, 8u, 10u};
    const uint32_t stock_frs[] = {0u, 1u, 2u, 3u, 4u, 6u, 7u, 8u, 9u, 10u, 11u, 12u}; /* 7 = NTSC 59.94p MUST stay stock! */
    int checks = 0;

    /* 1. PAL 50p (fr == 5) 4K main combs, sq=0 -> 3840x1600! */
    for (unsigned ki = 0; ki < 5u; ki++) {
        uint32_t comb = fk_combs[ki];
        CHECK(g3p5_resolve_track_packed(comb, 5u, 0u) == pk(3840u, 1600u));
        CHECK(g3p5_resolve_track_packed(comb, 5u, 1u) == 0u);
        CHECK(g3p5_resolve_track_packed(comb, 5u, 2u) == 0u);
        CHECK(g3p5_resolve_enc_packed(comb, 5u, 0u, 0u) == pk(3840u, 1600u));
        CHECK(g3p5_resolve_enc_packed(comb, 5u, 1u, 0u) == pk(3840u, 2160u));
        CHECK(g3p5_resolve_enc_packed(comb, 5u, 0u, 1u) == pk(3840u, 2160u));
    }

    /* 2. HD combs @ PAL 50p MUST stay stock! */
    for (unsigned ci = 0; ci < 5u; ci++) {
        CHECK(g3p5_resolve_track_packed(hd_combs[ci], 5u, 0u) == 0u);
        CHECK(g3p5_resolve_enc_packed(hd_combs[ci], 5u, 0u, 0u) == pk(1920u, 1080u));
    }

    /* 3. ALL other frame rates (INCLUDING fr==7 NTSC 59.94p and fr==2 PAL 25p!) MUST stay 100% stock! */
    for (unsigned fi = 0; fi < 12u; fi++) {
        uint32_t fr = stock_frs[fi];
        for (unsigned ki = 0; ki < 5u; ki++) {
            CHECK(g3p5_resolve_track_packed(fk_combs[ki], fr, 0u) == 0u);
            CHECK(g3p5_resolve_enc_packed(fk_combs[ki], fr, 0u, 0u) == pk(3840u, 2160u));
        }
    }

    /* 4. End-to-end g3p5_apply_enc_open_param struct writes */
    uint8_t enc_out[0x80], in_param[0x800];
    memset(enc_out, 0, sizeof(enc_out));
    memset(in_param, 0, sizeof(in_param));
    *(uint32_t *)(in_param + 0x770) = 5u; /* PAL 50p 4K -> 3840x1600 */
    g3p5_apply_enc_open_param(enc_out, in_param, 0u, 0x770u, 0u, 0u);
    CHECK(*(uint16_t *)(enc_out + 0x68) == 3840u && *(uint16_t *)(enc_out + 0x6a) == 1600u);

    *(uint32_t *)(in_param + 0x770) = 7u; /* NTSC 59.94p 4K -> MUST stay 3840x2160! */
    g3p5_apply_enc_open_param(enc_out, in_param, 0u, 0x770u, 0u, 0u);
    CHECK(*(uint16_t *)(enc_out + 0x68) == 3840u && *(uint16_t *)(enc_out + 0x6a) == 2160u);

    *(uint32_t *)(in_param + 0x78c) = 5u; /* Sub/Proxy stream @ PAL 50p -> MUST stay stock! */
    g3p5_apply_enc_open_param(enc_out, in_param, 1u, 0x78cu, 1u, 0u);
    CHECK(*(uint16_t *)(enc_out + 0x68) == 1920u && *(uint16_t *)(enc_out + 0x6a) == 1080u);

    printf("gate3_pal50_12b_file_resolver host tests: %d/%d PASS (PAL 50p 4K -> 3840x1600; NTSC 59.94p & 25p & HD & S&Q & Proxy stock)\n", checks, checks);
    return 0;
}
