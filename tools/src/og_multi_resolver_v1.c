/*
 * og_multi_resolver_v1.c — Pure, stateless, 0-ADRP Unified 6-Mode Open Gate resolver
 * Target: Sony ILCE-7CM2 (a7C II, Ver. 2.01) libmpr.so RX cave 0x2e4700..0x2e4ab0 (944 B)
 *
 * ZERO runtime executable code patching:
 *   Reads the mode selector passed from libmpr.so RW .bss (libmpr_base + 0x459f00):
 *     0x00000000 (cold boot) or 0x4f470001 -> Mode 1 (4K 3:2:   3840x2560 + 1920x1280, stock elst)
 *     0x4f470002                           -> Mode 2 (5.7K 3:2: 5760x3840 + 1920x1280 + HEVC elst=0)
 *     0x4f470003                           -> Mode 3 (6.9K 2.4:1: 6912x2880 + stock 1080p + HEVC elst=0)
 *     0x4f470004                           -> Mode 4 (5.7K 2.4:1: 5760x2400 + stock 1080p + HEVC elst=0)
 *     0x4f470005                           -> Mode 5 (4K 2.4:1:   3840x1600 + stock 1080p, stock elst, native Imola2 playback!)
 *     0x4f470000 (or any other value)      -> Mode 0 (Off 16:9: 100% stock dimensions & elst)
 *
 * Invariants:
 *   - 0 B .data, 0 B .bss, 0 .rodata tables, 0 ADRP/ADR instructions inside C resolver
 *   - S&Q (sq_mode==1) & Time-Lapse (sq_mode==2) stay 100% stock in all modes
 *   - Sub/proxy stream (is_sub!=0 or og_is_proxy_br) stays 100% stock in all modes
 *   - Non-target frame rates stay 100% stock in all modes
 */
#include <stdint.h>

#define OG_REG_4K   0x4f470001u
#define OG_REG_57K  0x4f470002u
#define OG_REG_69K  0x4f470003u
#define OG_REG_57A  0x4f470004u
#define OG_REG_4KA  0x4f470005u

static inline uint32_t og_decode_mode(uint32_t mode_reg) {
    if (mode_reg == 0u) return 1u;
    uint32_t d = mode_reg - 0x4f470000u;
    return (d <= 5u) ? d : 0u;
}

static inline int og_fr_ok(uint32_t fr, uint32_t family) {
    return fr == (family << 1); /* family 0 -> fr==0 (23.98p); family 1 -> fr==2 (25p) */
}

static inline int og_is_proxy_br(uint32_t br_enum) {
    /* Bitrate table 0x2d5ca8: 2=12M, 6=16M, 26=9M, 27=3M, 28=6M, 29=2M, 30=1M */
    return (br_enum == 2u) || (br_enum == 6u) || (br_enum - 26u <= 4u);
}

static inline int og_is_4k_comb(uint32_t comb) {
    return (comb <= 9u) && (((0x2a5u >> comb) & 1u) != 0u);
}

static inline uint32_t og_stock_wh(uint32_t comb) {
    if (og_is_4k_comb(comb)) return (2160u << 16) | 3840u;
    if (comb <= 10u && (((0x54au >> comb) & 1u) != 0u)) return (1080u << 16) | 1920u;
    if (comb == 4u || comb == 13u) return (4320u << 16) | 7680u;
    if (comb == 11u) return (720u  << 16) | 1280u;
    if (comb == 12u) return (2160u << 16) | 4096u;
    return 0u;
}

static inline uint32_t og_main_wh(uint32_t mode) {
    if (mode == 1u) return (2560u << 16) | 3840u; /* 4K 3:2 */
    if (mode == 2u) return (3840u << 16) | 5760u; /* 5.7K 3:2 */
    if (mode == 3u) return (2880u << 16) | 6912u; /* 6.9K 2.4:1 */
    if (mode == 4u) return (2400u << 16) | 5760u; /* 5.7K 2.4:1 */
    return (1600u << 16) | 3840u;                 /* 4K 2.4:1 (caller guarantees mode in 1..5) */
}

#if !defined(HOST_TEST) && !defined(__APPLE__)
__attribute__((noinline, section(".text.og_res_track")))
#else
__attribute__((noinline))
#endif
uint32_t og_resolve_track_packed_multi(uint32_t case_id, uint32_t fr, uint32_t br_enum,
                                       uint32_t sq_mode, uint32_t family, uint32_t mode_reg) {
    uint32_t mode = og_decode_mode(mode_reg);
    if (mode == 0u || sq_mode != 0u || family > 1u || !og_fr_ok(fr, family)) return 0u;
    if (og_is_4k_comb(case_id)) return og_main_wh(mode);
    if (mode <= 2u && (case_id == 3u || case_id == 10u || (case_id == 1u && !og_is_proxy_br(br_enum)))) {
        return (1280u << 16) | 1920u;
    }
    return 0u;
}

#ifndef HOST_TEST
static
#endif
uint32_t og_resolve_enc_packed_multi(uint32_t comb, uint32_t fr, uint32_t is_sub,
                                     uint32_t sq_mode, uint32_t family, uint32_t mode_reg) {
    uint32_t wh = og_stock_wh(comb);
    if (wh == 0u) return 0u;
    if (is_sub == 0u) {
        /* br_enum=0 (non-proxy) -> reuses the exact same 4K/HD resolution logic! */
        uint32_t ov = og_resolve_track_packed_multi(comb, fr, 0u, sq_mode, family, mode_reg);
        if (ov != 0u) wh = ov;
    }
    return wh;
}

#if !defined(HOST_TEST) && !defined(__APPLE__)
__attribute__((section(".text.og_apply_enc")))
#endif
void og_apply_enc_open_param_multi(uint8_t *enc_out, const uint8_t *in_param, uint32_t comb,
                                   uint32_t fr_offset, uint32_t is_sub, uint32_t sq_mode,
                                   uint32_t family, uint32_t mode_reg) {
    uint32_t fr = *(const uint32_t *)(in_param + fr_offset);
    uint32_t wh = og_resolve_enc_packed_multi(comb, fr, is_sub, sq_mode, family, mode_reg);
    if (wh != 0u) {
        *(uint16_t *)(enc_out + 0x68) = (uint16_t)(wh & 0xffffu);
        *(uint16_t *)(enc_out + 0x6a) = (uint16_t)(wh >> 16);
    }
}

#if !defined(HOST_TEST) && !defined(__APPLE__)
__attribute__((section(".text.og_res_elst")))
#endif
uint32_t og_resolve_elst_multi(uint32_t stock_val, uint32_t comb, uint32_t fr,
                               uint32_t sq_mode, uint32_t family, uint32_t mode_reg) {
    uint32_t mode = og_decode_mode(mode_reg);
    if ((uint32_t)(mode - 2u) <= 2u && sq_mode == 0u && family <= 1u && og_fr_ok(fr, family) &&
        (comb == 5u || comb == 7u)) {
        return 0u;
    }
    return stock_val;
}
