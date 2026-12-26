/*
 * highfps_scope_resolver_v1.c — Standalone 50p/60p 4K custom-height resolver for libmpr.so
 * Target: Sony ILCE-7CM2 (a7C II, Ver. 2.01) libmpr.so RX cave 0x2e4700..0x2e4ab0
 *
 * Used by:
 *   1. Mode A (100%-SAFE GO): highfps_scope_file_c2_v1  (HIGHFPS_H = 1600 -> 3840x1600 @ 50p/60p, stock elst!)
 *   2. Mode C 3:2 OG 60p:     ff60p_og32_file_c2_v1     (HIGHFPS_H = 2560 -> 3840x2560 @ 50p/60p, stock elst!)
 *
 * Strict invariants:
 *   - 0 B .data / .bss / .rodata / .got, 0 ADRP/ADR instructions!
 *   - Triggers ONLY for 4K main stream (og_is_4k_comb) at fr == 6 (50p) or fr == 7 (59.94p)
 *   - S&Q (sq_mode != 0), sub/proxy stream (is_sub != 0), 1080p, 24p/25p/30p/100p/120p stay 100% stock!
 *   - elst is NEVER modified (native Imola2 in-camera playback preserved!).
 */
#include <stdint.h>

#ifndef HIGHFPS_H
#define HIGHFPS_H 1600u
#endif

static inline int hf_fr_ok(uint32_t fr) {
    return (fr == 5u) || (fr == 7u); /* 5 = 50p (PAL), 7 = 59.94p (NTSC); libmpr ConvertFrameRateForCodec 0x2c3b78 */
}

static inline int hf_is_4k_comb(uint32_t comb) {
    /* Stock 4K comb bitmask: bits 0, 2, 5, 7, 9 -> 0x2a5 */
    return (comb <= 9u) && (((0x2a5u >> comb) & 1u) != 0u);
}

static inline uint32_t hf_stock_wh(uint32_t comb) {
    if (hf_is_4k_comb(comb)) return (2160u << 16) | 3840u;
    if (comb <= 10u && (((0x54au >> comb) & 1u) != 0u)) return (1080u << 16) | 1920u;
    if (comb == 4u || comb == 13u) return (4320u << 16) | 7680u;
    if (comb == 11u) return (720u << 16) | 1280u;
    if (comb == 12u) return (2160u << 16) | 4096u;
    return 0u;
}

#if !defined(HOST_TEST) && !defined(__APPLE__)
__attribute__((noinline, section(".text.hf_res_track")))
#else
__attribute__((noinline))
#endif
uint32_t hf_resolve_track_packed(uint32_t case_id, uint32_t fr, uint32_t sq_mode, uint32_t target_h) {
    if (sq_mode != 0u || !hf_fr_ok(fr) || !hf_is_4k_comb(case_id)) return 0u;
    return (target_h << 16) | 3840u;
}

#ifndef HOST_TEST
static
#endif
uint32_t hf_resolve_enc_packed(uint32_t comb, uint32_t fr, uint32_t is_sub, uint32_t sq_mode, uint32_t target_h) {
    uint32_t wh = hf_stock_wh(comb);
    if (wh == 0u) return 0u;
    if (is_sub == 0u) {
        uint32_t ov = hf_resolve_track_packed(comb, fr, sq_mode, target_h);
        if (ov != 0u) wh = ov;
    }
    return wh;
}

#if !defined(HOST_TEST) && !defined(__APPLE__)
__attribute__((section(".text.hf_apply_enc")))
#endif
void hf_apply_enc_open_param(uint8_t *enc_out, const uint8_t *in_param, uint32_t comb,
                             uint32_t fr_offset, uint32_t is_sub, uint32_t sq_mode, uint32_t target_h) {
    uint32_t fr = *(const uint32_t *)(in_param + fr_offset);
    uint32_t wh = hf_resolve_enc_packed(comb, fr, is_sub, sq_mode, target_h);
    if (wh != 0u) {
        *(uint16_t *)(enc_out + 0x68) = (uint16_t)(wh & 0xffffu);
        *(uint16_t *)(enc_out + 0x6a) = (uint16_t)(wh >> 16);
    }
}
