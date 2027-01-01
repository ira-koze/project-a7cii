/*
 * sq240p_file_resolver.c — Wave 32/54.4 True 200p PAL (1280x720) & 239.76p NTSC (1280x544) libmpr.so resolver
 * Target: Sony ILCE-7CM2 (a7C II, Ver. 2.01) libmpr.so RX cave 0x2e4700..0x2e4ab0
 *
 * Firmware Ver. 2.01 DefStruct::FrameRate (0..11) verified across ConvertFrameRateForCodec (0x2c3b78),
 * MP4TrackMerge (0x21f328, Q16.16 @ 0x2d5d78), and mdhd/mvhd timescale writers (0x222614, 0x2226e8):
 *   0=23.976p, 1=24p, 2=25p, 3=29.97p, 4=50i, 5=50p, 6=59.94i, 7=59.94p,
 *   8=100.000p PAL (0x00640000), 9=119.880p NTSC (0x0077e14f),
 *  10=200.000p PAL (0x00c80000 -> mdhd 200000), 11=239.760p NTSC (0x00efc29f -> mdhd 240000)!
 *
 * Strict invariants:
 *   - 0 B .data / .bss / .rodata / .got, 0 LSE, 0 FP/SIMD
 *   - Live toggleable via libmpr_base + 0x459f08 == 0x53513234 ('SQ24'):
 *       * enabled == 0: 100% stock 1920x1080 120p/100p (Normal + S&Q)
 *       * enabled == 1: Normal 100p/120p & S&Q 100/120fps -> 1280x720 (PAL) / 1280x544 (NTSC);
 *                       S&Q 1..60fps stays 100% stock 1920x1080 (zero stock av-cam rows modified!)
 *   - elst is NEVER modified (native Imola2 in-camera playback preserved!).
 */
#include <stdint.h>

static inline int sq24_is_proxy_br(uint32_t br_enum) {
    return (br_enum == 2u) || (br_enum == 6u) || (br_enum - 26u <= 4u);
}

static inline int sq24_is_4k_comb(uint32_t comb) {
    return (comb <= 9u) && (((0x2a5u >> comb) & 1u) != 0u);
}

static inline int sq24_is_hd_main_comb(uint32_t comb, uint32_t br_enum) {
    return (comb == 3u) || (comb == 10u) || (comb == 1u && !sq24_is_proxy_br(br_enum));
}

static inline uint32_t sq24_stock_wh(uint32_t comb) {
    if (sq24_is_4k_comb(comb)) return (2160u << 16) | 3840u;
    if (comb <= 10u && (((0x54au >> comb) & 1u) != 0u)) return (1080u << 16) | 1920u;
    if (comb == 4u || comb == 13u) return (4320u << 16) | 7680u;
    if (comb == 11u) return (720u << 16) | 1280u;
    if (comb == 12u) return (2160u << 16) | 4096u;
    return 0u;
}

/* MP4TrackMerge width/height resolver (called from 0x21f2f8). */
#if !defined(HOST_TEST) && !defined(__APPLE__)
__attribute__((noinline, section(".text.sq24_res_track")))
#else
__attribute__((noinline))
#endif
uint32_t sq24_resolve_track_packed(uint32_t case_id, uint32_t fr, uint32_t br_enum, uint32_t sq_cap_fps, uint32_t enabled) {
    if (!enabled) return 0u;
    if (!sq24_is_hd_main_comb(case_id, br_enum)) return 0u;
    if (sq_cap_fps == 0u) {
        if (fr == 8u || fr == 10u) return (720u << 16) | 1280u;
        if (fr == 9u || fr == 11u) return (544u << 16) | 1280u;
        return 0u;
    }
    if (sq_cap_fps == 100u || sq_cap_fps == 200u) return (720u << 16) | 1280u;
    if (sq_cap_fps == 120u || sq_cap_fps == 240u) return (544u << 16) | 1280u;
    return 0u;
}

/* MP4TrackMerge frame-rate upgrade resolver (called from 0x21f328). */
#if !defined(HOST_TEST) && !defined(__APPLE__)
__attribute__((noinline, section(".text.sq24_res_fps")))
#else
__attribute__((noinline))
#endif
uint32_t sq24_resolve_track_fr(uint32_t case_id, uint32_t fr, uint32_t br_enum, uint32_t sq_cap_fps, uint32_t enabled) {
    if (enabled && sq_cap_fps == 0u && sq24_is_hd_main_comb(case_id, br_enum)) {
        if (fr == 8u) return 10u; /* 100.000p -> 200.000p (0x00c80000, mdhd 200000) */
        if (fr == 9u) return 11u; /* 119.880p -> 239.760p (0x00efc29f, mdhd 240000) */
    }
    return fr;
}

/* SetMainReadyParam RecAttribute+0x11c frame-rate resolver (called from 0x0cbff8).
 * Keeps XavcsMovieWriter A/V accumulation (WaitForVideoInfoAccumulation / WaitForAudioInfoAccumulation),
 * chunk-frame table (0x2d0bf8: 96/120f), 90MHz tick table (0x2d0b30), TCUBConv, and XML sidecar
 * in 1:1 real-time sync at 200p/239.76p so continuous Normal Movie recording never overflows ES buffers.
 * S&Q (sq_mode==1), Time-Lapse (sq_mode==2), proxies, 4K, and OFF stay 100% stock! */
#if !defined(HOST_TEST) && !defined(__APPLE__)
__attribute__((noinline, section(".text.sq24_res_ready_fr")))
#else
__attribute__((noinline))
#endif
uint32_t sq24_resolve_ready_fr(uint32_t comb, uint32_t fr, uint32_t br_enum,
                               uint32_t sq_mode, uint32_t sq_cap_fps, uint32_t enabled) {
    if (sq_mode != 0u) return fr;
    return sq24_resolve_track_fr(comb, fr, br_enum, sq_cap_fps, enabled);
}

#ifndef HOST_TEST
static
#endif
uint32_t sq24_resolve_enc_packed(uint32_t comb, uint32_t fr, uint32_t is_sub, uint32_t sq_mode, uint32_t sq_cap_fps, uint32_t enabled) {
    uint32_t wh = sq24_stock_wh(comb);
    if (wh == 0u) return 0u;
    if (enabled && is_sub == 0u && sq_mode <= 1u) {
        uint32_t eff_sq = (sq_mode == 1u) ? sq_cap_fps : 0u;
        uint32_t ov = sq24_resolve_track_packed(comb, fr, 0u, eff_sq, 1u);
        if (ov != 0u) wh = ov;
    }
    return wh;
}

#if !defined(HOST_TEST) && !defined(__APPLE__)
__attribute__((section(".text.sq24_apply_enc")))
#endif
void sq24_apply_enc_open_param(uint8_t *enc_out, const uint8_t *in_param, uint32_t comb,
                               uint32_t fr_offset, uint32_t is_sub, uint32_t sq_mode, uint32_t enabled) {
    uint32_t fr         = *(const uint32_t *)(in_param + fr_offset);
    uint32_t sq_cap_fps = *(const uint16_t *)(in_param + 0x77cu);
    uint32_t wh         = sq24_resolve_enc_packed(comb, fr, is_sub, sq_mode, sq_cap_fps, enabled);
    if (wh != 0u) {
        *(uint16_t *)(enc_out + 0x68) = (uint16_t)(wh & 0xffffu);
        *(uint16_t *)(enc_out + 0x6a) = (uint16_t)(wh >> 16);
    }
}
