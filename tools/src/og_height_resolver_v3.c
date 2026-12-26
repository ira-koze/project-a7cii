/*
 * og_height_resolver_v3.c — Pure, stateless, 0-ADRP Dual-Res 4K+1080p Open Gate resolver
 * Target: Sony ILCE-7CM2 (a7C II, Ver. 2.01) libmpr.so RX cave 0x2e4700..0x2e4ab0 (944 B)
 *
 * Wave 3 Fixes over v2:
 *   1. Adds missing case_id == 0u (XAVC S 4K 8-bit 4:2:0) in MP4TrackMerge!
 *   2. Adds sq_mode == 0u guard across SetEncOpenParam, SetEncOpenParam2, and MP4TrackMerge
 *      so S&Q (sq_mode==1) and Time-Lapse (sq_mode==2) stay 100% stock 16:9!
 *   3. Gates BOTH 4K and HD overrides on is_sub == 0u (sub/proxy stream always stock).
 *   4. Pure register-immediate stock table -> 0 .rodata, 0 ADRP, 0 B .data/.bss!
 */
#include <stdint.h>

static inline int og_fr_ok(uint32_t fr, uint32_t family) {
    if (family == 0u) return fr == 0u; /* NTSC 23.98p */
    if (family == 1u) return fr == 2u; /* PAL 25p */
    return 0;
}

static inline int og_is_proxy_br(uint32_t br_enum) {
    /* Bitrate table 0x2d5ca8: 2=12M, 6=16M, 26=9M, 27=3M, 28=6M, 29=2M, 30=1M */
    return (br_enum == 2u) || (br_enum == 6u) || (br_enum >= 26u && br_enum <= 30u);
}

static inline uint32_t og_stock_wh(uint32_t comb) {
    if (comb == 0u || comb == 2u || comb == 5u || comb == 7u || comb == 9u) {
        return (2160u << 16) | 3840u;
    }
    if (comb == 1u || comb == 3u || comb == 6u || comb == 8u || comb == 10u) {
        return (1080u << 16) | 1920u;
    }
    if (comb == 4u)  return (4320u << 16) | 7680u;
    if (comb == 11u) return (720u  << 16) | 1280u;
    if (comb == 12u) return (2160u << 16) | 4096u;
    return 0u;
}

#if !defined(HOST_TEST) && !defined(__APPLE__)
__attribute__((section(".text.og_res_enc")))
#endif
uint32_t og_resolve_enc_packed_v3(uint32_t comb, uint32_t fr, uint32_t is_sub,
                                  uint32_t sq_mode, uint32_t family) {
    uint32_t wh = og_stock_wh(comb);
    if (wh == 0u) return 0u;
    if (is_sub == 0u && sq_mode == 0u && og_fr_ok(fr, family)) {
        if (comb == 0u || comb == 2u || comb == 5u || comb == 7u || comb == 9u) {
            wh = (2560u << 16) | 3840u;
        } else if (comb == 1u || comb == 3u || comb == 10u) {
            wh = (1280u << 16) | 1920u;
        }
    }
    return wh;
}

#if !defined(HOST_TEST) && !defined(__APPLE__)
__attribute__((section(".text.og_apply_enc")))
#endif
void og_apply_enc_open_param_v3(uint8_t *enc_out, const uint8_t *in_param, uint32_t comb,
                                uint32_t fr_offset, uint32_t is_sub, uint32_t sq_mode,
                                uint32_t family) {
    uint32_t fr = *(const uint32_t *)(in_param + fr_offset);
    uint32_t wh = og_resolve_enc_packed_v3(comb, fr, is_sub, sq_mode, family);
    if (wh != 0u) {
        *(uint16_t *)(enc_out + 0x68) = (uint16_t)(wh & 0xffffu);
        *(uint16_t *)(enc_out + 0x6a) = (uint16_t)(wh >> 16);
    }
}

#if !defined(HOST_TEST) && !defined(__APPLE__)
__attribute__((section(".text.og_res_track")))
#endif
uint32_t og_resolve_track_packed_v3(uint32_t case_id, uint32_t fr, uint32_t br_enum,
                                    uint32_t sq_mode, uint32_t family) {
    if (sq_mode != 0u || !og_fr_ok(fr, family)) return 0u;
    if (case_id == 0u || case_id == 2u || case_id == 5u || case_id == 7u || case_id == 9u) {
        return (2560u << 16) | 3840u;
    }
    if (case_id == 3u || case_id == 10u) {
        return (1280u << 16) | 1920u;
    }
    if (case_id == 1u && !og_is_proxy_br(br_enum)) {
        return (1280u << 16) | 1920u;
    }
    return 0u;
}
