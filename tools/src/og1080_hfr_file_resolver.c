/*
 * og1080_hfr_file_resolver.c — Wave 24 1080p 3:2 Open Gate @ 50p / 59.94p / 100p PAL libmpr.so resolver
 * Target: Sony ILCE-7CM2 (a7C II, Ver. 2.01) libmpr.so RX cave 0x2e4700..0x2e4ab0
 *
 * Strict invariants:
 *   - 0 B .data / .bss / .rodata / .got, 0 ADRP/ADR instructions
 *   - Triggers ONLY for HD main stream (comb in {3, 10} or comb==1 non-proxy) at:
 *       fr == 5  (50.00p PAL)
 *       fr == 7  (59.94p NTSC)
 *       fr == 10 (100.00p PAL)
 *     with sq_mode == 0 and is_sub == 0 -> 1920x1280!
 *   - 119.88p NTSC (fr == 11), 24p/25p/30p/50i/59.94i, 4K, S&Q (sq_mode != 0), and Proxy/Sub stay 100% stock!
 *   - elst is NEVER modified (native Imola2 in-camera playback preserved!).
 */
#include <stdint.h>

static inline int og10_fr_ok(uint32_t fr) {
    return (fr == 5u) || (fr == 7u) || (fr == 10u); /* 5=50p PAL, 7=59.94p NTSC, 10=100p PAL; NOT 11 (119.88p NTSC)! */
}

static inline int og10_is_proxy_br(uint32_t br_enum) {
    return (br_enum == 2u) || (br_enum == 6u) || (br_enum - 26u <= 4u);
}

static inline int og10_is_4k_comb(uint32_t comb) {
    return (comb <= 9u) && (((0x2a5u >> comb) & 1u) != 0u);
}

static inline int og10_is_hd_main_comb(uint32_t comb, uint32_t br_enum) {
    return (comb == 3u) || (comb == 10u) || (comb == 1u && !og10_is_proxy_br(br_enum));
}

static inline uint32_t og10_stock_wh(uint32_t comb) {
    if (og10_is_4k_comb(comb)) return (2160u << 16) | 3840u;
    if (comb <= 10u && (((0x54au >> comb) & 1u) != 0u)) return (1080u << 16) | 1920u;
    if (comb == 4u || comb == 13u) return (4320u << 16) | 7680u;
    if (comb == 11u) return (720u << 16) | 1280u;
    if (comb == 12u) return (2160u << 16) | 4096u;
    return 0u;
}

__attribute__((noinline, section(".text.og10_res_track")))
uint32_t og10_resolve_track_packed(uint32_t case_id, uint32_t fr, uint32_t br_enum, uint32_t sq_mode) {
    if (sq_mode != 0u || !og10_fr_ok(fr) || !og10_is_hd_main_comb(case_id, br_enum)) return 0u;
    return (1280u << 16) | 1920u;
}

#ifndef HOST_TEST
static
#endif
uint32_t og10_resolve_enc_packed(uint32_t comb, uint32_t fr, uint32_t is_sub, uint32_t sq_mode) {
    uint32_t wh = og10_stock_wh(comb);
    if (wh == 0u) return 0u;
    if (is_sub == 0u) {
        uint32_t ov = og10_resolve_track_packed(comb, fr, 0u, sq_mode);
        if (ov != 0u) wh = ov;
    }
    return wh;
}

__attribute__((section(".text.og10_apply_enc")))
void og10_apply_enc_open_param(uint8_t *enc_out, const uint8_t *in_param, uint32_t comb,
                               uint32_t fr_offset, uint32_t is_sub, uint32_t sq_mode) {
    uint32_t fr = *(const uint32_t *)(in_param + fr_offset);
    uint32_t wh = og10_resolve_enc_packed(comb, fr, is_sub, sq_mode);
    if (wh != 0u) {
        *(uint16_t *)(enc_out + 0x68) = (uint16_t)(wh & 0xffffu);
        *(uint16_t *)(enc_out + 0x6a) = (uint16_t)(wh >> 16);
    }
}
