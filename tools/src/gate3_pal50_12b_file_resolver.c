/*
 * gate3_pal50_12b_file_resolver.c — Wave 24 Mode 2: Gate 3 Mode B PAL 50p 2.40:1 (3840x1600) libmpr.so resolver
 * Target: Sony ILCE-7CM2 (a7C II, Ver. 2.01) libmpr.so RX cave 0x2e4700..0x2e4ab0
 *
 * Strict invariants:
 *   - 0 B .data / .bss / .rodata / .got, 0 ADRP/ADR instructions
 *   - Triggers STRICTLY ONLY for 4K main stream (comb in {0, 2, 5, 7, 9}) at fr == 5 (50.00p PAL ONLY!),
 *     sq_mode == 0, is_sub == 0 -> 3840x1600!
 *   - NTSC 59.94p (fr == 7), 24p/25p/30p/100p/120p, HD, S&Q (sq_mode != 0), and Proxy/Sub stay 100% stock!
 *   - elst is NEVER modified (native Imola2 in-camera playback preserved!).
 */
#include <stdint.h>

static inline int g3p5_fr_ok(uint32_t fr) {
    return (fr == 5u); /* 5 = 50.00p PAL ONLY (fr==7 59.94p NTSC stays 100% stock 3840x2160!) */
}

static inline int g3p5_is_4k_comb(uint32_t comb) {
    /* Stock 4K comb bitmask: bits 0, 2, 5, 7, 9 -> 0x2a5 */
    return (comb <= 9u) && (((0x2a5u >> comb) & 1u) != 0u);
}

static inline uint32_t g3p5_stock_wh(uint32_t comb) {
    if (g3p5_is_4k_comb(comb)) return (2160u << 16) | 3840u;
    if (comb <= 10u && (((0x54au >> comb) & 1u) != 0u)) return (1080u << 16) | 1920u;
    if (comb == 4u || comb == 13u) return (4320u << 16) | 7680u;
    if (comb == 11u) return (720u << 16) | 1280u;
    if (comb == 12u) return (2160u << 16) | 4096u;
    return 0u;
}

#if !defined(HOST_TEST) && !defined(__APPLE__)
__attribute__((noinline, section(".text.g3p5_res_track")))
#else
__attribute__((noinline))
#endif
uint32_t g3p5_resolve_track_packed(uint32_t case_id, uint32_t fr, uint32_t sq_mode) {
    if (sq_mode != 0u || !g3p5_fr_ok(fr) || !g3p5_is_4k_comb(case_id)) return 0u;
    return (1600u << 16) | 3840u;
}

#ifndef HOST_TEST
static
#endif
uint32_t g3p5_resolve_enc_packed(uint32_t comb, uint32_t fr, uint32_t is_sub, uint32_t sq_mode) {
    uint32_t wh = g3p5_stock_wh(comb);
    if (wh == 0u) return 0u;
    if (is_sub == 0u) {
        uint32_t ov = g3p5_resolve_track_packed(comb, fr, sq_mode);
        if (ov != 0u) wh = ov;
    }
    return wh;
}

#if !defined(HOST_TEST) && !defined(__APPLE__)
__attribute__((section(".text.g3p5_apply_enc")))
#endif
void g3p5_apply_enc_open_param(uint8_t *enc_out, const uint8_t *in_param, uint32_t comb,
                               uint32_t fr_offset, uint32_t is_sub, uint32_t sq_mode) {
    uint32_t fr = *(const uint32_t *)(in_param + fr_offset);
    uint32_t wh = g3p5_resolve_enc_packed(comb, fr, is_sub, sq_mode);
    if (wh != 0u) {
        *(uint16_t *)(enc_out + 0x68) = (uint16_t)(wh & 0xffffu);
        *(uint16_t *)(enc_out + 0x6a) = (uint16_t)(wh >> 16);
    }
}
