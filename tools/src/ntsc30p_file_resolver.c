/*
 * ntsc30p_file_resolver.c — Wave 27 29.97p / 30p Open Gate & CinemaScope libmpr.so resolver
 * Target: Sony ILCE-7CM2 (a7C II, Ver. 2.01) libmpr.so RX cave 0x2e4700..0x2e4ab0
 *
 * Invariants:
 *   - 0 B .data, 0 B .bss, 0 .rodata tables, 0 ADRP/ADR instructions, stock elst!
 *   - Triggers STRICTLY ONLY for 4K main stream (comb in {0, 2, 5, 7, 9}) at fr == 3 (29.97p NTSC ONLY!),
 *     sq_mode == 0, and is_sub == 0 -> 3840x2560 (og30p_4k) or 3840x1600 (scope30p_12b)!
 *   - Proven via Sony Ver. 2.01 libmpr.so ConvertFrameRateToNumer (0x2c3d0c) & ConvertFrameRateToNumerAndDenom (0x2c3c5c):
 *       fr=0 (23.98p), fr=1 (24p), fr=2 (25p), fr=3 (29.97p = 30000/1001 progressive!),
 *       fr=4 (50i), fr=5 (50p), fr=6 (59.94i), fr=7 (59.94p), fr=8..11 (100/120/200/240).
 *   - PAL 25p (fr == 2), 23.98p (fr == 0), 50p/59.94p/100p/120p, HD, S&Q (sq_mode != 0), and Proxy/Sub stay 100% stock!
 */
#include <stdint.h>

#ifndef NTSC30P_TARGET_H
#define NTSC30P_TARGET_H 2560u
#endif

static inline int n30_fr_ok(uint32_t fr) {
    return (fr == 3u); /* 3 = 29.97p (30000/1001 progressive) ONLY! */
}

static inline int n30_is_4k_comb(uint32_t comb) {
    /* 0=XAVC S 4K 420 8b, 2=XAVC S 4K 422 10b, 5=XAVC HS 4K 420 10b, 7=XAVC HS 4K 422 10b, 9=XAVC S-I 4K */
    return (comb <= 9u) && (((0x2a5u >> comb) & 1u) != 0u);
}

static inline uint32_t n30_stock_wh(uint32_t comb) {
    if (n30_is_4k_comb(comb)) return (2160u << 16) | 3840u;
    if (comb <= 10u && (((0x54au >> comb) & 1u) != 0u)) return (1080u << 16) | 1920u;
    if (comb == 4u || comb == 13u) return (4320u << 16) | 7680u;
    if (comb == 11u) return (720u  << 16) | 1280u;
    if (comb == 12u) return (2160u << 16) | 4096u;
    return 0u;
}

__attribute__((noinline, section(".text.n30_res_track")))
uint32_t n30_resolve_track_packed(uint32_t case_id, uint32_t fr, uint32_t sq_mode) {
    if (sq_mode != 0u || !n30_fr_ok(fr) || !n30_is_4k_comb(case_id)) return 0u;
    return (((uint32_t)NTSC30P_TARGET_H) << 16) | 3840u;
}

#ifndef HOST_TEST
static
#endif
uint32_t n30_resolve_enc_packed(uint32_t comb, uint32_t fr, uint32_t is_sub, uint32_t sq_mode) {
    uint32_t wh = n30_stock_wh(comb);
    if (wh == 0u) return 0u;
    if (is_sub == 0u) {
        uint32_t ov = n30_resolve_track_packed(comb, fr, sq_mode);
        if (ov != 0u) wh = ov;
    }
    return wh;
}

__attribute__((section(".text.n30_apply_enc")))
void n30_apply_enc_open_param(uint8_t *enc_out, const uint8_t *in_param, uint32_t comb,
                              uint32_t fr_offset, uint32_t is_sub, uint32_t sq_mode) {
    uint32_t fr = *(const uint32_t *)(in_param + fr_offset);
    uint32_t wh = n30_resolve_enc_packed(comb, fr, is_sub, sq_mode);
    if (wh != 0u) {
        *(uint16_t *)(enc_out + 0x68) = (uint16_t)(wh & 0xffffu);
        *(uint16_t *)(enc_out + 0x6a) = (uint16_t)(wh >> 16);
    }
}
