/*
 * og_57_69_resolver_v2.c — Pure, stateless, 0-ADRP Auto-Safe 5.7K & 6.9K resolver (Wave 3)
 * Target: Sony ILCE-7CM2 (a7C II, Ver. 2.01) libmpr.so RX cave 0x2e4700..0x2e4ab0 (944 B)
 *
 * Wave 3 Fixes over v1:
 *   1. Adds sq_mode == 0u guard across ALL FOUR hooks (SetEncOpenParam, SetEncOpenParam2,
 *      MP4TrackMerge via 0x11e3b4 -> [x1,#0x28], and HEVC_elst_gate via [x21,#0x134]) so
 *      S&Q (sq_mode==1) and Time-Lapse (sq_mode==2) stay 100% stock 16:9 & stock elst!
 *   2. Gates BOTH 4K and HD overrides on is_sub == 0u (sub/proxy stream always stock).
 *   3. 0 B .data, 0 B .bss, 0 .rodata tables, 0 ADRP/ADR instructions!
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

static inline uint32_t og_main_wh(uint32_t mode) {
    if (mode == 0u) return (3840u << 16) | 5760u; /* 5.7K 3:2 */
    if (mode == 1u) return (2880u << 16) | 6912u; /* 6.9K 2.4:1 */
    return 0u;
}

#if !defined(HOST_TEST) && !defined(__APPLE__)
__attribute__((section(".text.og_res_enc")))
#endif
uint32_t og_resolve_enc_packed_v2(uint32_t comb, uint32_t fr, uint32_t is_sub,
                                  uint32_t sq_mode, uint32_t family, uint32_t mode) {
    uint32_t wh = og_stock_wh(comb);
    if (wh == 0u) return 0u;
    if (is_sub == 0u && sq_mode == 0u && og_fr_ok(fr, family)) {
        if (comb == 0u || comb == 2u || comb == 5u || comb == 7u || comb == 9u) {
            uint32_t mwh = og_main_wh(mode);
            if (mwh != 0u) wh = mwh;
        } else if (mode == 0u && (comb == 1u || comb == 3u || comb == 10u)) {
            wh = (1280u << 16) | 1920u;
        }
    }
    return wh;
}

#if !defined(HOST_TEST) && !defined(__APPLE__)
__attribute__((section(".text.og_apply_enc")))
#endif
void og_apply_enc_open_param_v2(uint8_t *enc_out, const uint8_t *in_param, uint32_t comb,
                                uint32_t fr_offset, uint32_t is_sub, uint32_t sq_mode,
                                uint32_t family, uint32_t mode) {
    uint32_t fr = *(const uint32_t *)(in_param + fr_offset);
    uint32_t wh = og_resolve_enc_packed_v2(comb, fr, is_sub, sq_mode, family, mode);
    if (wh != 0u) {
        *(uint16_t *)(enc_out + 0x68) = (uint16_t)(wh & 0xffffu);
        *(uint16_t *)(enc_out + 0x6a) = (uint16_t)(wh >> 16);
    }
}

#if !defined(HOST_TEST) && !defined(__APPLE__)
__attribute__((section(".text.og_res_track")))
#endif
uint32_t og_resolve_track_packed_v2(uint32_t case_id, uint32_t fr, uint32_t br_enum,
                                    uint32_t sq_mode, uint32_t family, uint32_t mode) {
    if (sq_mode != 0u || !og_fr_ok(fr, family)) return 0u;
    if (case_id == 0u || case_id == 2u || case_id == 5u || case_id == 7u || case_id == 9u) {
        return og_main_wh(mode);
    }
    if (mode == 0u) {
        if (case_id == 3u || case_id == 10u) {
            return (1280u << 16) | 1920u;
        }
        if (case_id == 1u && !og_is_proxy_br(br_enum)) {
            return (1280u << 16) | 1920u;
        }
    }
    return 0u;
}

#if !defined(HOST_TEST) && !defined(__APPLE__)
__attribute__((section(".text.og_res_elst")))
#endif
uint32_t og_resolve_elst_v2(uint32_t stock_val, uint32_t comb, uint32_t fr,
                            uint32_t sq_mode, uint32_t family) {
    if (sq_mode == 0u && og_fr_ok(fr, family) && (comb == 5u || comb == 7u)) {
        return 0u;
    }
    return stock_val;
}
