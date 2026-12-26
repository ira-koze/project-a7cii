/*
 * og58k_50p_file_resolver.c — Wave 35 Feature B: 5.8K (5760x2400) 12-Bit PAL 50p +
 *                             Full-Frame 3.5K Oversampled 1080p 50p/59.94p libmpr.so Resolver
 *
 * Target: Sony ILCE-7CM2 (a7C II, Firmware Ver. 2.01) libmpr.so RX cave 0x2e4700..0x2e4ab0
 *
 * Strictly stateless, 0 B .data/.bss/.rodata, 0 ADRP/ADR, 0 ARMv8.1 LSE, 0 FP/SIMD.
 *
 * Exact Routing Matrix:
 *   - PAL 50p 4K Main (`fr == 5u && sq_mode == 0u && is_sub == 0u && comb in {0,2,5,7,9}`):
 *       -> 5760x2400 (12-bit unbinned 27-block V-ROI 7008x2640 -> 5760x2400, T_ro = 18.942 ms <= 19.2 ms!)
 *       -> Conditional HEVC_elst = 0 strictly for M=1 HEVC (`comb in {5, 7}`) at `fr == 5u, sq_mode == 0u`.
 *   - Full-Frame 3.5K Oversampled 1080p 50p/59.94p (`comb in {1,3,6,8,10}`, `fr in {5, 7}`):
 *       -> 1920x1080 native 10-bit 4:2:2 XAVC S HD / XAVC S-I HD (100% stock container geometry!).
 *   - All other frame rates (23.98p fr=0, 25p fr=2, 29.97p fr=3, NTSC 59.94p 4K fr=7,
 *     100p fr=8, 120p fr=9), Proxy/Sub streams (`is_sub == 1`), and S&Q/Time-Lapse (`sq_mode != 0`):
 *       -> 100% UNTOUCHED STOCK!
 */
#include <stdint.h>

#define P58F_TARGET_W  5760u
#define P58F_TARGET_H  2400u
#define P58F_TARGET_FR 5u    /* libmpr DefStruct::FrameRate 5 = 50.00p PAL */

static inline uint32_t p58f_stock_wh(uint32_t comb) {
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
__attribute__((section(".text.p58f_res_enc")))
#endif
uint32_t p58f_resolve_enc_packed(uint32_t comb, uint32_t fr, uint32_t is_sub, uint32_t sq_mode) {
    uint32_t wh = p58f_stock_wh(comb);
    if (wh == 0u) return 0u;
    if (is_sub == 0u && sq_mode == 0u && fr == P58F_TARGET_FR) {
        if (comb == 0u || comb == 2u || comb == 5u || comb == 7u || comb == 9u) {
            return (P58F_TARGET_H << 16) | P58F_TARGET_W;
        }
    }
    return wh;
}

#if !defined(HOST_TEST) && !defined(__APPLE__)
__attribute__((section(".text.p58f_apply_enc")))
#endif
void p58f_apply_enc_open_param(uint8_t *enc_out, const uint8_t *in_param, uint32_t comb,
                               uint32_t fr_offset, uint32_t is_sub, uint32_t sq_mode) {
    uint32_t fr = *(const uint32_t *)(in_param + fr_offset);
    uint32_t wh = p58f_resolve_enc_packed(comb, fr, is_sub, sq_mode);
    if (wh != 0u) {
        *(uint16_t *)(enc_out + 0x68) = (uint16_t)(wh & 0xffffu);
        *(uint16_t *)(enc_out + 0x6a) = (uint16_t)(wh >> 16);
    }
}

#if !defined(HOST_TEST) && !defined(__APPLE__)
__attribute__((section(".text.p58f_res_track")))
#endif
uint32_t p58f_resolve_track_packed(uint32_t case_id, uint32_t fr, uint32_t sq_mode) {
    if (sq_mode != 0u || fr != P58F_TARGET_FR) return 0u;
    if (case_id == 0u || case_id == 2u || case_id == 5u || case_id == 7u || case_id == 9u) {
        return (P58F_TARGET_H << 16) | P58F_TARGET_W;
    }
    return 0u;
}

/* M = 1 HEVC 5.8K 50p streams have zero B-frame composition offset; zero edit-list start strictly for PAL 50p HEVC! */
#if !defined(HOST_TEST) && !defined(__APPLE__)
__attribute__((section(".text.p58f_res_elst")))
#endif
uint32_t p58f_resolve_elst(uint32_t stock_val, uint32_t comb, uint32_t fr, uint32_t sq_mode) {
    if (sq_mode == 0u && fr == P58F_TARGET_FR && (comb == 5u || comb == 7u)) {
        return 0u;
    }
    return stock_val;
}
