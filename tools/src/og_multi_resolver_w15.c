/*
 * og_multi_resolver_w15.c — Wave 15.1 Unified 6-Mode Open Gate + High-FPS 50p/60p resolver
 * Target: Sony ILCE-7CM2 (a7C II, Ver. 2.01) libmpr.so RX cave 0x2e4700..0x2e4ab0 (944 B)
 *
 * Wave 15.1 Fix (#308):
 *   - 24p (fr==0, family==0) and 25p (fr==2, family==1) via mode_reg (libmpr+0x459f00):
 *     100% identical to Wave 14 across all 6 modes (0..5)!
 *   - 50p (fr==6, family==1) and 59.94p (fr==7, family==0) via ff60p_reg (libmpr+0x459f04):
 *       * ff60p_reg == 0x46460002 (Mode C 3:2 OG): 3840x2560 (stock elst!)
 *       * ff60p_reg == 0x46460003 (Mode C 2.4:1):  3840x1600 (stock elst!)
 *       * ALL OTHER VALUES (0, 0x46460000, 0x46460001): stock 3840x2160 (0 override!)
 *         Matches og_multi_file_w15's stock 2160 60p/50p av-cam.bin profiles so 4K 60p/50p
 *         recording works cleanly across ALL 6 Open Gate modes (0..5) & Gate 2 16:9!
 *   - 0 B .data / .bss / .rodata / .got, 0 ADRP/ADR inside C resolver
 *   - S&Q, Time-Lapse, and Proxy streams stay 100% stock in all modes.
 */
#include <stdint.h>

#define FF60P_REG_16X9  0x46460001u
#define FF60P_REG_3X2   0x46460002u
#define FF60P_REG_241   0x46460003u

static inline uint32_t og_decode_mode(uint32_t mode_reg) {
    if (mode_reg == 0u) return 1u;
    uint32_t d = mode_reg - 0x4f470000u;
    return (d <= 5u) ? d : 0u;
}

static inline int og_base_fr_ok(uint32_t fr, uint32_t family) {
#ifdef OG_BUILD_FF60P_OG32_UNIFIED
    (void)family;
    return (fr == 0u || fr == 2u); /* NTSC 23.98p + PAL 25p */
#else
    return fr == (family << 1);
#endif
}

static inline int og_highfps_fr_ok(uint32_t fr, uint32_t family) {
    /* libmpr.so ConvertFrameRateForCodec @ 0x2c3b78 (jump table 0x2e3600):
     *   fr=4 -> 50i, fr=5 -> 50p (PAL), fr=6 -> 59.94i, fr=7 -> 59.94p (NTSC)! */
#ifdef OG_BUILD_FF60P_OG32_UNIFIED
    (void)family;
    return (fr == 5u || fr == 7u); /* PAL 50p (5) + NTSC 59.94p (7) */
#else
    return fr == (7u - (family << 1)); /* family=0 NTSC -> 7 (59.94p), family=1 PAL -> 5 (50p) */
#endif
}

static inline int og_is_proxy_br(uint32_t br_enum) {
    return (br_enum == 2u) || (br_enum == 6u) || (br_enum - 26u <= 4u);
}

static inline int og_is_4k_comb(uint32_t comb) {
    return (comb <= 9u) && (((0x2a5u >> comb) & 1u) != 0u);
}

static inline uint32_t og_stock_wh(uint32_t comb) {
    if (og_is_4k_comb(comb)) return (2160u << 16) | 3840u;
    if (comb <= 10u && (((0x54au >> comb) & 1u) != 0u)) return (1080u << 16) | 1920u;
    if (comb == 4u || comb == 13u) return (4320u << 16) | 7680u;
    if (comb == 11u) return (720u << 16) | 1280u;
    if (comb == 12u) return (2160u << 16) | 4096u;
    return 0u;
}

static inline uint32_t og_main_wh(uint32_t mode) {
    /* Packed 5-bit heights/160 for modes 1..5: [16, 24, 18, 15, 10] -> 2560, 3840, 2880, 2400, 1600 */
    uint32_t h = (((0x00a7cb10u >> ((mode - 1u) * 5u)) & 31u) * 160u);
    uint32_t w = (mode == 3u) ? 6912u : ((mode & 1u) ? 3840u : 5760u);
    return (h << 16) | w;
}

#if !defined(HOST_TEST) && !defined(__APPLE__)
__attribute__((noinline, section(".text.og_res_track")))
#else
__attribute__((noinline))
#endif
uint32_t og_resolve_track_packed_w15(uint32_t case_id, uint32_t fr, uint32_t br_enum,
                                     uint32_t sq_mode, uint32_t family, uint64_t regs_packed) {
    if (sq_mode != 0u) return 0u;
    uint32_t mode = og_decode_mode((uint32_t)regs_packed);
    int is_hf = og_highfps_fr_ok(fr, family);
    if (is_hf) {
        uint32_t fd = (uint32_t)(regs_packed >> 32) - 0x46460000u;
#ifdef OG_BUILD_FF60P_OG32_UNIFIED
        mode = (fd == 1u) ? 0u : (fd == 3u) ? 5u : 1u; /* default 3840x2560 @ 50p/60p! */
#else
        mode = (fd == 2u) ? 1u : (fd == 3u) ? 5u : 0u; /* stock 3840x2160 @ 50p/60p unless explicitly 3:2/2.4:1! */
#endif
    } else if (!og_base_fr_ok(fr, family)) {
        return 0u;
    }
    if (mode == 0u) return 0u;
    if (og_is_4k_comb(case_id)) return og_main_wh(mode);
    if (!is_hf && mode <= 2u && (case_id == 3u || case_id == 10u || (case_id == 1u && !og_is_proxy_br(br_enum)))) {
        return (1280u << 16) | 1920u;
    }
    return 0u;
}

#ifndef HOST_TEST
static
#endif
uint32_t og_resolve_enc_packed_w15(uint32_t comb, uint32_t fr, uint32_t is_sub,
                                   uint32_t sq_mode, uint32_t family, uint64_t regs_packed) {
    uint32_t wh = og_stock_wh(comb);
    if (wh == 0u) return 0u;
    if (is_sub == 0u) {
        uint32_t ov = og_resolve_track_packed_w15(comb, fr, 0u, sq_mode, family, regs_packed);
        if (ov != 0u) wh = ov;
    }
    return wh;
}

#if !defined(HOST_TEST) && !defined(__APPLE__)
__attribute__((section(".text.og_apply_enc")))
#endif
void og_apply_enc_open_param_w15(uint8_t *enc_out, const uint8_t *in_param, uint32_t comb,
                                 uint32_t fr_offset, uint32_t is_sub, uint32_t sq_mode,
                                 uint32_t family, uint64_t regs_packed) {
    uint32_t fr = *(const uint32_t *)(in_param + fr_offset);
    uint32_t wh = og_resolve_enc_packed_w15(comb, fr, is_sub, sq_mode, family, regs_packed);
    if (wh != 0u) {
        *(uint16_t *)(enc_out + 0x68) = (uint16_t)(wh & 0xffffu);
        *(uint16_t *)(enc_out + 0x6a) = (uint16_t)(wh >> 16);
    }
}

#if !defined(HOST_TEST) && !defined(__APPLE__)
__attribute__((section(".text.og_res_elst")))
#endif
uint32_t og_resolve_elst_w15(uint32_t stock_val, uint32_t comb, uint32_t fr,
                             uint32_t sq_mode, uint32_t family, uint32_t mode_reg) {
    uint32_t mode = og_decode_mode(mode_reg);
    if ((uint32_t)(mode - 2u) <= 2u && sq_mode == 0u && og_base_fr_ok(fr, family) &&
        (comb == 5u || comb == 7u)) {
        return 0u;
    }
    return stock_val;
}
