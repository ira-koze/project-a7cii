/*
 * og_allfps_file_resolver.c — Wave 30 Unified All-FPS Open Gate libmpr.so Resolver (og_allfps_file_c2_v1)
 * Target: Sony ILCE-7CM2 (a7C II, Ver. 2.01) libmpr.so RX cave 0x2e4700..0x2e4ab0 (944 B budget)
 *
 * Firmware Ver. 2.01 DefStruct::FrameRate (0..11) verified across all 4 libmpr.so tables:
 *   0=23.976p, 1=24p, 2=25p, 3=29.97p, 4=50i, 5=50p, 6=59.94i, 7=59.94p,
 *   8=100.000p PAL, 9=119.880p NTSC, 10=200p, 11=239.76p.
 *
 * Strict invariants:
 *   - 0 B .data / .bss / .rodata / .got, 0 ADRP/ADR, 0 LSE, 0 FP/SIMD
 *   - 4K Main (comb in {0, 2, 5, 7, 9}, sq_mode == 0, is_sub == 0):
 *       fr in {0 (23.98p), 2 (25p), 3 (29.97p), 5 (50p), 7 (59.94p)} -> 3840x2560!
 *       (fr in {8, 9} 4K100p/120p stay 100% stock — 0 paid 4K120p license touches!)
 *   - FREE XAVC S HD Main (comb in {3, 10} or comb==1 non-proxy, sq_mode == 0, is_sub == 0):
 *       fr in {8 (100p PAL), 9 (119.88p NTSC)} -> 1920x1280!
 *       (fr in {0..7, 10, 11} stay 100% stock!)
 *   - S&Q (sq_mode != 0), Proxy/Sub (is_sub != 0 or proxy br_enum), 8K, 720p, DCI stay 100% stock!
 *   - elst is NEVER modified (native Imola2 in-camera playback preserved!).
 */
#include <stdint.h>

static inline int afps_is_proxy_br(uint32_t br_enum) {
    return (br_enum == 2u) || (br_enum == 6u) || (br_enum - 26u <= 4u);
}

static inline int afps_is_4k_comb(uint32_t comb) {
    return (comb <= 9u) && (((0x2a5u >> comb) & 1u) != 0u);
}

static inline int afps_is_hd_main_comb(uint32_t comb, uint32_t br_enum) {
    return (comb == 3u) || (comb == 10u) || (comb == 1u && !afps_is_proxy_br(br_enum));
}

/* 4K Open Gate fr bitmask: bits {0, 2, 3, 5, 7} = 0xAD */
static inline int afps_4k_fr_ok(uint32_t fr) {
    return (fr <= 7u) && (((0xADu >> fr) & 1u) != 0u);
}

/* HD 100p/119.88p Open Gate fr: {8, 9} ONLY */
static inline int afps_hd_fr_ok(uint32_t fr) {
    return (fr == 8u) || (fr == 9u);
}

static inline uint32_t afps_stock_wh(uint32_t comb) {
    if (afps_is_4k_comb(comb)) return (2160u << 16) | 3840u;
    if (comb <= 10u && (((0x54au >> comb) & 1u) != 0u)) return (1080u << 16) | 1920u;
    if (comb == 4u || comb == 13u) return (4320u << 16) | 7680u;
    if (comb == 11u) return (720u << 16) | 1280u;
    if (comb == 12u) return (2160u << 16) | 4096u;
    return 0u;
}

#if !defined(HOST_TEST) && !defined(__APPLE__)
__attribute__((noinline, section(".text.afps_res_track")))
#else
__attribute__((noinline))
#endif
uint32_t afps_resolve_track_packed(uint32_t case_id, uint32_t fr, uint32_t br_enum, uint32_t sq_mode) {
    if (sq_mode != 0u) return 0u;
    if (afps_is_4k_comb(case_id) && afps_4k_fr_ok(fr)) {
        return (2560u << 16) | 3840u;
    }
    if (afps_is_hd_main_comb(case_id, br_enum) && afps_hd_fr_ok(fr)) {
        return (1280u << 16) | 1920u;
    }
    return 0u;
}

#ifndef HOST_TEST
static
#endif
uint32_t afps_resolve_enc_packed(uint32_t comb, uint32_t fr, uint32_t is_sub, uint32_t sq_mode) {
    uint32_t wh = afps_stock_wh(comb);
    if (wh == 0u) return 0u;
    if (is_sub == 0u) {
        uint32_t ov = afps_resolve_track_packed(comb, fr, 0u, sq_mode);
        if (ov != 0u) wh = ov;
    }
    return wh;
}

#if !defined(HOST_TEST) && !defined(__APPLE__)
__attribute__((section(".text.afps_apply_enc")))
#endif
void afps_apply_enc_open_param(uint8_t *enc_out, const uint8_t *in_param, uint32_t comb,
                               uint32_t fr_offset, uint32_t is_sub, uint32_t sq_mode) {
    uint32_t fr = *(const uint32_t *)(in_param + fr_offset);
    uint32_t wh = afps_resolve_enc_packed(comb, fr, is_sub, sq_mode);
    if (wh != 0u) {
        *(uint16_t *)(enc_out + 0x68) = (uint16_t)(wh & 0xffffu);
        *(uint16_t *)(enc_out + 0x6a) = (uint16_t)(wh >> 16);
    }
}
