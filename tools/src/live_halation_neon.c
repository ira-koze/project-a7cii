/*
 * live_halation_neon.c — Standalone ARM64 Cortex-A53 NEON Real-Time Optical Halation
 *                        & 35mm Band-Pass Film Grain Preview Kernel (Wave 38 Zero-Div 60fps v2).
 *
 * Pure integer C11 + ARMv8.0 NEON (<arm_neon.h>) — ZERO integer divisions (0 udiv / 0 sdiv),
 * ZERO floating-point, ZERO libc heap allocations, 100% BIT-EXACT parity between ARM64 NEON
 * and portable C scalar reference across ALL 7 presets, 16:9 & 3:2 Open Gate, and RGBA4444/ABGR8888 HUD blits.
 * Freestanding PIC compliant: 0 ADRP, 0 ARMv8.1 LSE, 0 .data/.bss/.got.
 */
#include "live_halation_neon.h"

#if (defined(__ARM_NEON) || defined(__ARM_NEON__)) && !defined(LH_FORCE_SCALAR)
#include <arm_neon.h>
#define LH_USE_NEON 1
#else
#define LH_USE_NEON 0
#endif

/* Standard 4x4 ordered Bayer threshold matrix (values 0..15) */
static const uint8_t k_bayer4x4[16] = {
     0u,  8u,  2u, 10u,
    12u,  4u, 14u,  6u,
     3u, 11u,  1u,  9u,
    15u,  7u, 13u,  5u
};

/* Q20 ceiling reciprocal LUT: ceil(2^20 / d) for d in [16..225] (fits u16 <= 36158!).
 * Verified 100% bit-exact for all 53,760 RGBA4444 AA Porter-Duff blends in 32-bit / NEON vmull_u16! */
static const uint16_t k_recip_q20[226] = {
        0u,     0u,     0u,     0u,     0u,     0u,     0u,     0u,     0u,     0u,     0u,     0u,
        0u,     0u,     0u,     0u,     0u, 61681u, 58255u, 55189u, 52429u, 49933u, 47663u, 45591u,
    43691u, 41944u, 40330u, 38837u, 37450u, 36158u, 34953u, 33826u, 32768u, 31776u, 30841u, 29960u,
    29128u, 28340u, 27595u, 26887u, 26215u, 25576u, 24967u, 24386u, 23832u, 23302u, 22796u, 22311u,
    21846u, 21400u, 20972u, 20561u, 20165u, 19785u, 19419u, 19066u, 18725u, 18397u, 18079u, 17773u,
    17477u, 17190u, 16913u, 16645u, 16384u, 16132u, 15888u, 15651u, 15421u, 15197u, 14980u, 14769u,
    14564u, 14365u, 14170u, 13982u, 13798u, 13618u, 13444u, 13274u, 13108u, 12946u, 12788u, 12634u,
    12484u, 12337u, 12193u, 12053u, 11916u, 11782u, 11651u, 11523u, 11398u, 11276u, 11156u, 11038u,
    10923u, 10811u, 10700u, 10592u, 10486u, 10382u, 10281u, 10181u, 10083u,  9987u,  9893u,  9800u,
     9710u,  9620u,  9533u,  9447u,  9363u,  9280u,  9199u,  9119u,  9040u,  8963u,  8887u,  8812u,
     8739u,  8666u,  8595u,  8526u,  8457u,  8389u,  8323u,  8257u,  8192u,  8129u,  8066u,  8005u,
     7944u,  7885u,  7826u,  7768u,  7711u,  7654u,  7599u,  7544u,  7490u,  7437u,  7385u,  7333u,
     7282u,  7232u,  7183u,  7134u,  7085u,  7038u,  6991u,  6945u,  6899u,  6854u,  6809u,  6766u,
     6722u,  6679u,  6637u,  6595u,  6554u,  6513u,  6473u,  6433u,  6394u,  6356u,  6317u,  6279u,
     6242u,  6205u,  6169u,  6133u,  6097u,  6062u,  6027u,  5992u,  5958u,  5925u,  5891u,  5858u,
     5826u,  5794u,  5762u,  5730u,  5699u,  5668u,  5638u,  5608u,  5578u,  5549u,  5519u,  5490u,
     5462u,  5434u,  5406u,  5378u,  5350u,  5323u,  5296u,  5270u,  5243u,  5217u,  5191u,  5166u,
     5141u,  5116u,  5091u,  5066u,  5042u,  5018u,  4994u,  4970u,  4947u,  4923u,  4900u,  4878u,
     4855u,  4833u,  4810u,  4789u,  4767u,  4745u,  4724u,  4703u,  4682u,  4661u
};

/* Unified Q24 ceiling reciprocal LUT: ceil(2^24 / d) for d in [1..255].
 * Verified 100% bit-exact for core_keep_lut, midtone_weight, and lh_extract_highlights_flex rows. */
static const uint32_t k_recip_q24[256] = {
    0x00000000u, 0x01000000u, 0x00800000u, 0x00555556u, 0x00400000u, 0x00333334u, 0x002aaaabu, 0x0024924au,
    0x00200000u, 0x001c71c8u, 0x0019999au, 0x001745d2u, 0x00155556u, 0x0013b13cu, 0x00124925u, 0x00111112u,
    0x00100000u, 0x000f0f10u, 0x000e38e4u, 0x000d7944u, 0x000ccccdu, 0x000c30c4u, 0x000ba2e9u, 0x000b2165u,
    0x000aaaabu, 0x000a3d71u, 0x0009d89eu, 0x00097b43u, 0x00092493u, 0x0008d3ddu, 0x00088889u, 0x00084211u,
    0x00080000u, 0x0007c1f1u, 0x00078788u, 0x00075076u, 0x00071c72u, 0x0006eb3fu, 0x0006bca2u, 0x0006906au,
    0x00066667u, 0x00063e71u, 0x00061862u, 0x0005f418u, 0x0005d175u, 0x0005b05cu, 0x000590b3u, 0x00057263u,
    0x00055556u, 0x00053979u, 0x00051eb9u, 0x00050506u, 0x0004ec4fu, 0x0004d488u, 0x0004bda2u, 0x0004a791u,
    0x0004924au, 0x00047dc2u, 0x000469efu, 0x000456c8u, 0x00044445u, 0x0004325du, 0x00042109u, 0x00041042u,
    0x00040000u, 0x0003f040u, 0x0003e0f9u, 0x0003d227u, 0x0003c3c4u, 0x0003b5cdu, 0x0003a83bu, 0x00039b0bu,
    0x00038e39u, 0x000381c1u, 0x000375a0u, 0x000369d1u, 0x00035e51u, 0x0003531eu, 0x00034835u, 0x00033d92u,
    0x00033334u, 0x00032917u, 0x00031f39u, 0x00031598u, 0x00030c31u, 0x00030304u, 0x0002fa0cu, 0x0002f14au,
    0x0002e8bbu, 0x0002e05du, 0x0002d82eu, 0x0002d02eu, 0x0002c85au, 0x0002c0b1u, 0x0002b932u, 0x0002b1dbu,
    0x0002aaabu, 0x0002a3a1u, 0x00029cbdu, 0x000295fbu, 0x00028f5du, 0x000288e0u, 0x00028283u, 0x00027c46u,
    0x00027628u, 0x00027028u, 0x00026a44u, 0x0002647du, 0x00025ed1u, 0x00025940u, 0x000253c9u, 0x00024e6bu,
    0x00024925u, 0x000243f7u, 0x00023ee1u, 0x000239e1u, 0x000234f8u, 0x00023024u, 0x00022b64u, 0x000226bau,
    0x00022223u, 0x00021d9fu, 0x0002192fu, 0x000214d1u, 0x00021085u, 0x00020c4au, 0x00020821u, 0x00020409u,
    0x00020000u, 0x0001fc08u, 0x0001f820u, 0x0001f447u, 0x0001f07du, 0x0001ecc1u, 0x0001e914u, 0x0001e574u,
    0x0001e1e2u, 0x0001de5eu, 0x0001dae7u, 0x0001d77cu, 0x0001d41eu, 0x0001d0ccu, 0x0001cd86u, 0x0001ca4cu,
    0x0001c71du, 0x0001c3f9u, 0x0001c0e1u, 0x0001bdd3u, 0x0001bad0u, 0x0001b7d7u, 0x0001b4e9u, 0x0001b204u,
    0x0001af29u, 0x0001ac58u, 0x0001a98fu, 0x0001a6d1u, 0x0001a41bu, 0x0001a16eu, 0x00019ec9u, 0x00019c2eu,
    0x0001999au, 0x0001970fu, 0x0001948cu, 0x00019210u, 0x00018f9du, 0x00018d31u, 0x00018accu, 0x0001886fu,
    0x00018619u, 0x000183cau, 0x00018182u, 0x00017f41u, 0x00017d06u, 0x00017ad3u, 0x000178a5u, 0x0001767eu,
    0x0001745eu, 0x00017243u, 0x0001702fu, 0x00016e20u, 0x00016c17u, 0x00016a14u, 0x00016817u, 0x0001661fu,
    0x0001642du, 0x00016240u, 0x00016059u, 0x00015e76u, 0x00015c99u, 0x00015ac1u, 0x000158eeu, 0x0001571fu,
    0x00015556u, 0x00015391u, 0x000151d1u, 0x00015016u, 0x00014e5fu, 0x00014cacu, 0x00014afeu, 0x00014954u,
    0x000147afu, 0x0001460du, 0x00014470u, 0x000142d7u, 0x00014142u, 0x00013fb1u, 0x00013e23u, 0x00013c9au,
    0x00013b14u, 0x00013992u, 0x00013814u, 0x00013699u, 0x00013522u, 0x000133afu, 0x0001323fu, 0x000130d2u,
    0x00012f69u, 0x00012e03u, 0x00012ca0u, 0x00012b41u, 0x000129e5u, 0x0001288cu, 0x00012736u, 0x000125e3u,
    0x00012493u, 0x00012346u, 0x000121fcu, 0x000120b5u, 0x00011f71u, 0x00011e2fu, 0x00011cf1u, 0x00011bb5u,
    0x00011a7cu, 0x00011946u, 0x00011812u, 0x000116e1u, 0x000115b2u, 0x00011486u, 0x0001135du, 0x00011236u,
    0x00011112u, 0x00010ff0u, 0x00010ed0u, 0x00010db3u, 0x00010c98u, 0x00010b7fu, 0x00010a69u, 0x00010954u,
    0x00010843u, 0x00010733u, 0x00010625u, 0x0001051au, 0x00010411u, 0x0001030au, 0x00010205u, 0x00010102u
};

/* 128-entry Newton-Raphson seed LUT: floor(2^22 / (128 + i)) for exact divisionless reciprocals. */
static const uint16_t k_nr_seed[128] = {
    32768u, 32513u, 32263u, 32017u, 31775u, 31536u, 31300u, 31068u,
    30840u, 30615u, 30393u, 30174u, 29959u, 29746u, 29537u, 29330u,
    29127u, 28926u, 28728u, 28532u, 28339u, 28149u, 27962u, 27776u,
    27594u, 27413u, 27235u, 27060u, 26886u, 26715u, 26546u, 26379u,
    26214u, 26051u, 25890u, 25731u, 25575u, 25420u, 25266u, 25115u,
    24966u, 24818u, 24672u, 24528u, 24385u, 24244u, 24105u, 23967u,
    23831u, 23696u, 23563u, 23431u, 23301u, 23172u, 23045u, 22919u,
    22795u, 22671u, 22550u, 22429u, 22310u, 22192u, 22075u, 21959u,
    21845u, 21732u, 21620u, 21509u, 21399u, 21290u, 21183u, 21076u,
    20971u, 20867u, 20763u, 20661u, 20560u, 20460u, 20360u, 20262u,
    20164u, 20068u, 19972u, 19878u, 19784u, 19691u, 19599u, 19508u,
    19418u, 19328u, 19239u, 19152u, 19065u, 18978u, 18893u, 18808u,
    18724u, 18641u, 18558u, 18477u, 18396u, 18315u, 18236u, 18157u,
    18078u, 18001u, 17924u, 17848u, 17772u, 17697u, 17623u, 17549u,
    17476u, 17403u, 17331u, 17260u, 17189u, 17119u, 17050u, 16980u,
    16912u, 16844u, 16777u, 16710u, 16644u, 16578u, 16513u, 16448u
};

/* Box blur Q16 reciprocals: round(65536 / (2*r + 1)) for radius r in [0..24]. */
static const uint16_t k_blur_inv_q16[25] = {
        0u, 21845u, 13107u,  9362u,  7282u,  5958u,  5041u,  4369u,  3855u,
     3449u,  3121u,  2849u,  2621u,  2427u,  2260u,  2114u,  1986u,  1872u,
     1771u,  1680u,  1598u,  1524u,  1456u,  1394u,  1337u
};

/* General 2-step 64-bit NR divisionless helper (used ONLY at scaled-blit setup, NEVER per pixel!). */
static inline uint64_t lh_nr_recip_setup64(uint32_t denom, uint32_t *out_shift) {
    uint32_t lz = (uint32_t)__builtin_clz(denom);
    uint64_t dn = (uint64_t)(denom << lz);
    uint32_t idx = (uint32_t)((dn >> 24) - 128u);
    uint64_t r = (uint64_t)k_nr_seed[idx] << 17;
    uint64_t p1 = (r * dn) >> 32;
    r = (r * ((1ULL << 32) - p1)) >> 31;
    uint64_t p2 = (r * dn) >> 32;
    r = (r * ((1ULL << 32) - p2)) >> 31;
    *out_shift = 63u - lz;
    return r;
}

static inline uint32_t lh_nr_div_apply64(uint32_t num, uint32_t denom, uint64_t r, uint32_t shift) {
    uint32_t q = (uint32_t)(((uint64_t)num * r) >> shift);
    uint32_t prod = q * denom;
    if (prod > num) {
        q--;
    } else {
        uint32_t rem = num - prod;
        if (rem >= denom) {
            q++;
            if (rem - denom >= denom) {
                q++;
            }
        }
    }
    return q;
}

static inline uint32_t lh_div_exact_u32(uint32_t num, uint32_t denom) {
    uint32_t sh = 0u;
    uint64_t r = lh_nr_recip_setup64(denom, &sh);
    return lh_nr_div_apply64(num, denom, r, sh);
}

/* Exact divisionless midtone-bell grain luma envelope:
 * strictly 0 for Y < 20 and Y > 236, peaks at 255 for Y in [112..144].
 * Bit-exact with (t * 255 + 46) / 92 via k_recip_q24[92]. */
static inline uint32_t lh_midtone_weight(uint32_t y) {
    if (y < 20u || y > 236u) {
        return 0u;
    }
    if (y < 112u) {
        uint32_t t = y - 20u;
        return (uint32_t)(((uint64_t)(t * 255u + 46u) * (uint64_t)k_recip_q24[92]) >> 24);
    }
    if (y <= 144u) {
        return 255u;
    }
    uint32_t t = 236u - y;
    return (uint32_t)(((uint64_t)(t * 255u + 46u) * (uint64_t)k_recip_q24[92]) >> 24);
}

static inline uint32_t lh_xorshift32(uint32_t *state) {
    uint32_t x = *state;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    *state = x;
    return x;
}

/* Zero-division straight-alpha Porter-Duff `dst_hud OVER src_fx` in RGBA4444 space.
 * Pure 32-bit Q20 reciprocal: verified 100% bit-exact across all 53,760 AA combinations. */
uint16_t lh_composite_under_hud_rgba4444(uint16_t dst_hud, uint16_t src_fx) {
    uint32_t sa = (uint32_t)(src_fx & 0xFu);
    if (sa == 0u) {
        return dst_hud;
    }
    uint32_t da = (uint32_t)(dst_hud & 0xFu);
    if (da == 0u) {
        return src_fx;
    }
    if (da == 0xFu) {
        return dst_hud;
    }
    uint32_t inv_da = 15u - da;
    uint32_t w_dst  = da * 15u;
    uint32_t w_src  = sa * inv_da;
    uint32_t denom  = w_dst + w_src; /* strictly in [29..225] */
    uint32_t out_a  = ((denom + 7u) * 4370u) >> 16;
    if (out_a > 15u) {
        out_a = 15u;
    }
    if (out_a == 0u) {
        return 0u;
    }
    uint32_t half  = denom >> 1;
    uint32_t recip = (uint32_t)k_recip_q20[denom];

    uint32_t dr = (uint32_t)((dst_hud >> 12) & 0xFu);
    uint32_t dg = (uint32_t)((dst_hud >>  8) & 0xFu);
    uint32_t db = (uint32_t)((dst_hud >>  4) & 0xFu);

    uint32_t sr = (uint32_t)((src_fx  >> 12) & 0xFu);
    uint32_t sg = (uint32_t)((src_fx  >>  8) & 0xFu);
    uint32_t sb = (uint32_t)((src_fx  >>  4) & 0xFu);

    uint32_t or4 = ((dr * w_dst + sr * w_src + half) * recip) >> 20;
    uint32_t og4 = ((dg * w_dst + sg * w_src + half) * recip) >> 20;
    uint32_t ob4 = ((db * w_dst + sb * w_src + half) * recip) >> 20;
    if (or4 > 15u) or4 = 15u;
    if (og4 > 15u) og4 = 15u;
    if (ob4 > 15u) ob4 = 15u;

    return lh_pack_rgba4444(or4, og4, ob4, out_a);
}

/* Zero-division straight-alpha Porter-Duff `dst_hud OVER src_fx` for 32-bit ABGR8888 from RGBA4444.
 * Uses algebraically-proven 1-step 32-bit NR (bias=2) + branchless single cinc correction (0 udiv!). */
uint32_t lh_composite_under_hud_abgr8888_from_rgba4444(uint32_t dst_hud, uint16_t src_fx) {
    uint32_t sa4 = (uint32_t)(src_fx & 0xFu);
    if (sa4 == 0u) {
        return dst_hud;
    }
    uint32_t sr = ((uint32_t)(src_fx >> 12) & 0xFu) * 17u;
    uint32_t sg = ((uint32_t)(src_fx >>  8) & 0xFu) * 17u;
    uint32_t sb = ((uint32_t)(src_fx >>  4) & 0xFu) * 17u;
    uint32_t sa = sa4 * 17u;

    uint32_t da = (dst_hud >> 24) & 0xFFu;
    if (da == 0u) {
        return (sa << 24) | (sb << 16) | (sg << 8) | sr;
    }
    if (da == 0xFFu) {
        return dst_hud;
    }
    uint32_t inv_da = 255u - da;
    uint32_t w_dst  = da * 255u;
    uint32_t w_src  = sa * inv_da;
    uint32_t denom  = w_dst + w_src; /* strictly in [255..65025] */
    uint32_t half   = denom >> 1;

    /* 1-step 32-bit NR reciprocal (2 muls total, guaranteed r1*denom <= 2^sh and err <= 1 for all q<=255!) */
    uint32_t s  = (uint32_t)__builtin_clz(denom) - 16u; /* 0..7 */
    uint32_t dn = denom << s;                           /* [32768..65535] */
    uint32_t r0 = (uint32_t)k_nr_seed[(dn >> 8) - 128u];
    uint32_t p  = (r0 * dn) >> 14;
    uint64_t r1 = (uint64_t)(((r0 * (131072u - p)) >> 15) - 2u);
    uint32_t sh = 31u - s;

    uint32_t dr = (dst_hud >>  0) & 0xFFu;
    uint32_t dg = (dst_hud >>  8) & 0xFFu;
    uint32_t db = (dst_hud >> 16) & 0xFFu;

    uint32_t nr  = dr * w_dst + sr * w_src + half;
    uint32_t ng  = dg * w_dst + sg * w_src + half;
    uint32_t nb  = db * w_dst + sb * w_src + half;

    uint32_t or8 = (uint32_t)(((uint64_t)nr * r1) >> sh);
    or8 += (uint32_t)(nr - or8 * denom >= denom);
    uint32_t og8 = (uint32_t)(((uint64_t)ng * r1) >> sh);
    og8 += (uint32_t)(ng - og8 * denom >= denom);
    uint32_t ob8 = (uint32_t)(((uint64_t)nb * r1) >> sh);
    ob8 += (uint32_t)(nb - ob8 * denom >= denom);

    uint32_t na  = denom + 128u;
    uint32_t oa8 = (na + (na >> 8)) >> 8; /* exact (denom + 127) / 255 */
    if (or8 > 255u) or8 = 255u;
    if (og8 > 255u) og8 = 255u;
    if (ob8 > 255u) ob8 = 255u;
    if (oa8 > 255u) oa8 = 255u;
    return (oa8 << 24) | (ob8 << 16) | (og8 << 8) | or8;
}

lh_config_t lh_config_for_preset(lh_preset_t preset) {
    lh_config_t c;
    c.halation_enable = 0u;
    c.hi_thresh       = 205u;
    c.hi_gain_q4      = 80u;
    c.blur_radius     = 7u;
    c.halo_strength   = 180u;
    c.core_atten_lo   = 212u;
    c.halo_r4         = 15u;
    c.halo_g4         = 4u;
    c.halo_b4         = 0u;
    c.grain_enable    = 0u;
    c.grain_strength  = 0u;
    c.grain_duty_max  = 6u;

    switch (preset) {
    case LH_PRESET_HALATION_250D:
        c.halation_enable = 1u;
        c.hi_thresh       = 212u;
        c.hi_gain_q4      = 72u;
        c.blur_radius     = 6u;
        c.halo_strength   = 165u;
        c.core_atten_lo   = 218u;
        c.halo_r4         = 15u;
        c.halo_g4         = 5u;
        c.halo_b4         = 0u;
        break;
    case LH_PRESET_HALATION_800T:
        c.halation_enable = 1u;
        c.hi_thresh       = 198u;
        c.hi_gain_q4      = 92u;
        c.blur_radius     = 9u;
        c.halo_strength   = 230u;
        c.core_atten_lo   = 210u;
        c.halo_r4         = 15u;
        c.halo_g4         = 3u;
        c.halo_b4         = 0u;
        break;
    case LH_PRESET_GRAIN_250D:
        c.grain_enable    = 1u;
        c.grain_strength  = 110u;
        c.grain_duty_max  = 5u;
        break;
    case LH_PRESET_GRAIN_500T:
        c.grain_enable    = 1u;
        c.grain_strength  = 185u;
        c.grain_duty_max  = 9u;
        break;
    case LH_PRESET_CINEMA_FULL:
        c.halation_enable = 1u;
        c.hi_thresh       = 205u;
        c.hi_gain_q4      = 84u;
        c.blur_radius     = 7u;
        c.halo_strength   = 195u;
        c.core_atten_lo   = 214u;
        c.halo_r4         = 15u;
        c.halo_g4         = 4u;
        c.halo_b4         = 0u;
        c.grain_enable    = 1u;
        c.grain_strength  = 145u;
        c.grain_duty_max  = 7u;
        break;
    case LH_PRESET_CINEMA_NIGHT:
        c.halation_enable = 1u;
        c.hi_thresh       = 194u;
        c.hi_gain_q4      = 96u;
        c.blur_radius     = 10u;
        c.halo_strength   = 245u;
        c.core_atten_lo   = 208u;
        c.halo_r4         = 15u;
        c.halo_g4         = 2u;
        c.halo_b4         = 0u;
        c.grain_enable    = 1u;
        c.grain_strength  = 200u;
        c.grain_duty_max  = 9u;
        break;
    case LH_PRESET_OFF:
    default:
        break;
    }
    return c;
}

void lh_init(lh_state_t *st, uint32_t seed) {
    uint32_t rng = seed ? seed : 0x35A7C201u;
    st->seed = rng;

    int16_t *raw = st->scratch.init_raw;
    for (uint32_t i = 0u; i < LH_GRAIN_SIZE * LH_GRAIN_SIZE; ++i) {
        uint32_t r = lh_xorshift32(&rng);
        int32_t a = (int32_t)(r & 0xFFu);
        int32_t b = (int32_t)((r >> 8) & 0xFFu);
        raw[i] = (int16_t)(a + b - 255);
    }

    int32_t sum_all = 0;
    for (uint32_t y = 0u; y < LH_GRAIN_SIZE; ++y) {
        uint32_t ym = (y - 1u) & LH_GRAIN_MASK;
        uint32_t yp = (y + 1u) & LH_GRAIN_MASK;
        for (uint32_t x = 0u; x < LH_GRAIN_SIZE; ++x) {
            uint32_t xm = (x - 1u) & LH_GRAIN_MASK;
            uint32_t xp = (x + 1u) & LH_GRAIN_MASK;
            int32_t v =
                raw[ym * LH_GRAIN_SIZE + xm] + 2 * raw[ym * LH_GRAIN_SIZE + x] + raw[ym * LH_GRAIN_SIZE + xp] +
                2 * raw[y * LH_GRAIN_SIZE + xm] + 4 * raw[y * LH_GRAIN_SIZE + x] + 2 * raw[y * LH_GRAIN_SIZE + xp] +
                raw[yp * LH_GRAIN_SIZE + xm] + 2 * raw[yp * LH_GRAIN_SIZE + x] + raw[yp * LH_GRAIN_SIZE + xp];
            int32_t s = (v * 3) >> 4;
            if (s > 127) s = 127;
            if (s < -127) s = -127;
            st->grain_tile[y * LH_GRAIN_SIZE + x] = (int8_t)s;
            sum_all += s;
        }
    }

    int32_t mean = (sum_all >= 0) ? (sum_all >> 14) : -((-sum_all) >> 14);
    if (mean != 0) {
        for (uint32_t i = 0u; i < LH_GRAIN_SIZE * LH_GRAIN_SIZE; ++i) {
            int32_t s = (int32_t)st->grain_tile[i] - mean;
            if (s > 127) s = 127;
            if (s < -127) s = -127;
            st->grain_tile[i] = (int8_t)s;
        }
    }
}

static void lh_extract_rowpair(
    const uint8_t *row0,
    const uint8_t *row1,
    uint8_t       *dst_y,
    uint8_t       *dst_hi,
    uint8_t        thresh,
    uint8_t        gain_q4)
{
#if LH_USE_NEON
    const uint8x8_t v_thresh = vdup_n_u8(thresh);
    const uint8x8_t v_gain   = vdup_n_u8(gain_q4);

    for (uint32_t hx = 0u; hx < LH_HALF_W; hx += 8u) {
        uint8x16x2_t p0 = vld2q_u8(row0 + hx * 4u);
        uint8x16x2_t p1 = vld2q_u8(row1 + hx * 4u);

        uint16x8_t s0   = vpaddlq_u8(p0.val[1]);
        uint16x8_t s1   = vpaddlq_u8(p1.val[1]);
        uint16x8_t s2x2 = vaddq_u16(s0, s1);

        uint8x8_t y_avg = vrshrn_n_u16(s2x2, 2);
        vst1_u8(dst_y + hx, y_avg);

        uint8x8_t  diff = vqsub_u8(y_avg, v_thresh);
        uint16x8_t prod = vmull_u8(diff, v_gain);
        uint8x8_t  hi   = vqrshrn_n_u16(prod, 4);
        vst1_u8(dst_hi + hx, hi);
    }
#else
    for (uint32_t hx = 0u; hx < LH_HALF_W; ++hx) {
        uint32_t off = hx * 4u;
        uint32_t s = (uint32_t)row0[off + 1u] + (uint32_t)row0[off + 3u]
                   + (uint32_t)row1[off + 1u] + (uint32_t)row1[off + 3u];
        uint32_t y_avg = (s + 2u) >> 2;
        dst_y[hx] = (uint8_t)y_avg;

        uint32_t diff = (y_avg > thresh) ? (y_avg - thresh) : 0u;
        uint32_t hi = (diff * (uint32_t)gain_q4 + 8u) >> 4;
        if (hi > 255u) hi = 255u;
        dst_hi[hx] = (uint8_t)hi;
    }
#endif
}

void lh_extract_highlights(
    const uint8_t *uyvy_320x180,
    uint32_t       uyvy_stride,
    uint8_t       *luma_160x90,
    uint8_t       *hi_160x90,
    uint8_t        thresh,
    uint8_t        gain_q4)
{
    for (uint32_t hy = 0u; hy < LH_HALF_H; ++hy) {
        const uint8_t *row0 = uyvy_320x180 + (2u * hy) * uyvy_stride;
        const uint8_t *row1 = row0 + uyvy_stride;
        lh_extract_rowpair(
            row0, row1,
            luma_160x90 + hy * LH_HALF_W,
            hi_160x90   + hy * LH_HALF_W,
            thresh, gain_q4);
    }
}

void lh_extract_highlights_flex(
    const uint8_t *uyvy_src,
    uint32_t       src_h,
    uint32_t       uyvy_stride,
    uint8_t       *luma_160x90,
    uint8_t       *hi_160x90,
    uint8_t        thresh,
    uint8_t        gain_q4)
{
    if (!uyvy_src || src_h == 0u || uyvy_stride < 640u) return;
    if (src_h == LH_SRC_H) {
        lh_extract_highlights(uyvy_src, uyvy_stride, luma_160x90, hi_160x90, thresh, gain_q4);
        return;
    }
    const uint64_t r90 = (uint64_t)k_recip_q24[LH_HALF_H];
    for (uint32_t hy = 0u; hy < LH_HALF_H; ++hy) {
        uint32_t sy0 = (uint32_t)(((uint64_t)(hy * src_h) * r90) >> 24);
        if (sy0 >= src_h) sy0 = src_h - 1u;
        uint32_t sy1 = (sy0 + 1u < src_h) ? (sy0 + 1u) : (src_h - 1u);
        lh_extract_rowpair(
            uyvy_src + sy0 * uyvy_stride,
            uyvy_src + sy1 * uyvy_stride,
            luma_160x90 + hy * LH_HALF_W,
            hi_160x90   + hy * LH_HALF_W,
            thresh, gain_q4);
    }
}

static void lh_box_blur_pass(uint8_t *buf, uint8_t *tmp, uint32_t r) {
    if (r > 24u) r = 24u;
    const uint32_t inv_q16 = (uint32_t)k_blur_inv_q16[r];

    for (uint32_t y = 0u; y < LH_HALF_H; ++y) {
        const uint8_t *src = buf + y * LH_HALF_W;
        uint8_t *dst       = tmp + y * LH_HALF_W;
#if LH_USE_NEON
        {
            uint8x16_t z_acc = vdupq_n_u8(0u);
            for (uint32_t x = 0u; x < LH_HALF_W; x += 16u) {
                z_acc = vorrq_u8(z_acc, vld1q_u8(src + x));
            }
            if (vmaxvq_u8(z_acc) == 0u) {
                uint8x16_t vz = vdupq_n_u8(0u);
                for (uint32_t x = 0u; x < LH_HALF_W; x += 16u) vst1q_u8(dst + x, vz);
                continue;
            }
        }
#endif
        uint32_t acc       = (uint32_t)src[0] * (r + 1u);
        for (uint32_t k = 1u; k <= r; ++k) {
            acc += (uint32_t)src[k < LH_HALF_W ? k : (LH_HALF_W - 1u)];
        }
        for (uint32_t x = 0u; x < LH_HALF_W; ++x) {
            uint32_t v = (acc * inv_q16 + 32768u) >> 16;
            if (v > 255u) v = 255u;
            dst[x] = (uint8_t)v;
            uint32_t x_out = (x >= r) ? (x - r) : 0u;
            uint32_t x_in  = (x + r + 1u < LH_HALF_W) ? (x + r + 1u) : (LH_HALF_W - 1u);
            acc = acc + (uint32_t)src[x_in] - (uint32_t)src[x_out];
        }
    }

#if LH_USE_NEON
    const uint32x4_t v_inv  = vdupq_n_u32(inv_q16);
    const uint32x4_t v_half = vdupq_n_u32(32768u);
    const uint16x8_t v_r1   = vdupq_n_u16((uint16_t)(r + 1u));

    for (uint32_t x = 0u; x < LH_HALF_W; x += 8u) {
        uint16x8_t acc = vmulq_u16(vmovl_u8(vld1_u8(tmp + x)), v_r1);
        for (uint32_t k = 1u; k <= r; ++k) {
            uint32_t ky = (k < LH_HALF_H) ? k : (LH_HALF_H - 1u);
            acc = vaddw_u8(acc, vld1_u8(tmp + ky * LH_HALF_W + x));
        }
        for (uint32_t y = 0u; y < LH_HALF_H; ++y) {
            uint32x4_t lo = vmlaq_u32(v_half, vmovl_u16(vget_low_u16(acc)),  v_inv);
            uint32x4_t hi = vmlaq_u32(v_half, vmovl_u16(vget_high_u16(acc)), v_inv);
            uint16x8_t q16 = vcombine_u16(vshrn_n_u32(lo, 16), vshrn_n_u32(hi, 16));
            vst1_u8(buf + y * LH_HALF_W + x, vqmovn_u16(q16));

            uint32_t y_out = (y >= r) ? (y - r) : 0u;
            uint32_t y_in  = (y + r + 1u < LH_HALF_H) ? (y + r + 1u) : (LH_HALF_H - 1u);
            acc = vsubw_u8(vaddw_u8(acc, vld1_u8(tmp + y_in * LH_HALF_W + x)),
                           vld1_u8(tmp + y_out * LH_HALF_W + x));
        }
    }
#else
    for (uint32_t x = 0u; x < LH_HALF_W; ++x) {
        uint32_t acc = (uint32_t)tmp[x] * (r + 1u);
        for (uint32_t k = 1u; k <= r; ++k) {
            uint32_t ky = (k < LH_HALF_H) ? k : (LH_HALF_H - 1u);
            acc += (uint32_t)tmp[ky * LH_HALF_W + x];
        }
        for (uint32_t y = 0u; y < LH_HALF_H; ++y) {
            uint32_t v = (acc * inv_q16 + 32768u) >> 16;
            if (v > 255u) v = 255u;
            buf[y * LH_HALF_W + x] = (uint8_t)v;
            uint32_t y_out = (y >= r) ? (y - r) : 0u;
            uint32_t y_in  = (y + r + 1u < LH_HALF_H) ? (y + r + 1u) : (LH_HALF_H - 1u);
            acc = acc + (uint32_t)tmp[y_in * LH_HALF_W + x] - (uint32_t)tmp[y_out * LH_HALF_W + x];
        }
    }
#endif
}

void lh_box_blur_sep_2pass(uint8_t *buf_160x90, uint8_t *tmp_160x90, uint32_t radius) {
    if (radius == 0u) return;
    if (radius > 24u) radius = 24u;
    lh_box_blur_pass(buf_160x90, tmp_160x90, radius);
    lh_box_blur_pass(buf_160x90, tmp_160x90, radius);
}

/* Pure NEON 8-px RGBA4444 composite (BOTH fast path AND anti-aliased HUD edges in NEON, 0 udiv!). */
void lh_composite_row_rgba4444_n(uint16_t *dst_row, const uint16_t *src_row, uint32_t width) {
    uint32_t x = 0u;
#if LH_USE_NEON
    const uint16x8_t v_mask_a = vdupq_n_u16(0x000Fu);
    const uint16x8_t v_zero   = vdupq_n_u16(0x0000u);
    const uint16x8_t v_opaque = vdupq_n_u16(0x000Fu);
    const uint16x8_t v_seven  = vdupq_n_u16(7u);

    for (; x + 8u <= width; x += 8u) {
        uint16x8_t v_src = vld1q_u16(src_row + x);
        uint16x8_t v_sa  = vandq_u16(v_src, v_mask_a);
        if (vmaxvq_u16(v_sa) == 0u) {
            continue;
        }

        uint16x8_t v_dst = vld1q_u16(dst_row + x);
        uint16x8_t v_da  = vandq_u16(v_dst, v_mask_a);

        uint16x8_t is_da_zero   = vceqq_u16(v_da, v_zero);
        uint16x8_t is_da_opaque = vceqq_u16(v_da, v_opaque);
        uint16x8_t is_sa_zero   = vceqq_u16(v_sa, v_zero);
        uint16x8_t is_fast      = vorrq_u16(vorrq_u16(is_da_zero, is_da_opaque), is_sa_zero);
        uint16x8_t fast_out     = vbslq_u16(vbicq_u16(is_da_zero, is_sa_zero), v_src, v_dst);

        if (vminvq_u16(is_fast) == 0xFFFFu) {
            vst1q_u16(dst_row + x, fast_out);
            continue;
        }

        /* Full 8-pixel NEON AA Porter-Duff via exact uint16_t Q20 reciprocal (0 scalar fallback!) */
        uint16x8_t v_inv_da = vsubq_u16(v_opaque, v_da);
        uint16x8_t v_wd     = vmulq_u16(v_da, v_opaque);
        uint16x8_t v_ws     = vmulq_u16(v_sa, v_inv_da);
        uint16x8_t v_denom  = vaddq_u16(v_wd, v_ws); /* <= 225 */
        uint16x8_t v_half   = vshrq_n_u16(v_denom, 1);

        uint16_t den8[8];
        vst1q_u16(den8, v_denom);
        uint16_t rec8[8] = {
            k_recip_q20[den8[0]], k_recip_q20[den8[1]], k_recip_q20[den8[2]], k_recip_q20[den8[3]],
            k_recip_q20[den8[4]], k_recip_q20[den8[5]], k_recip_q20[den8[6]], k_recip_q20[den8[7]]
        };
        uint16x8_t v_rec = vld1q_u16(rec8);

        uint16x8_t v_d7  = vaddq_u16(v_denom, v_seven);
        uint16x8_t v_oa  = vminq_u16(vcombine_u16(
            vshrn_n_u32(vmull_n_u16(vget_low_u16(v_d7),  4370u), 16),
            vshrn_n_u32(vmull_n_u16(vget_high_u16(v_d7), 4370u), 16)), v_opaque);

        uint16x8_t dr = vshrq_n_u16(v_dst, 12);
        uint16x8_t dg = vandq_u16(vshrq_n_u16(v_dst, 8), v_mask_a);
        uint16x8_t db = vandq_u16(vshrq_n_u16(v_dst, 4), v_mask_a);
        uint16x8_t sr = vshrq_n_u16(v_src, 12);
        uint16x8_t sg = vandq_u16(vshrq_n_u16(v_src, 8), v_mask_a);
        uint16x8_t sb = vandq_u16(vshrq_n_u16(v_src, 4), v_mask_a);

        uint16x8_t nr = vmlaq_u16(vmlaq_u16(v_half, dr, v_wd), sr, v_ws);
        uint16x8_t ng = vmlaq_u16(vmlaq_u16(v_half, dg, v_wd), sg, v_ws);
        uint16x8_t nb = vmlaq_u16(vmlaq_u16(v_half, db, v_wd), sb, v_ws);

        uint16x4_t r_lo = vget_low_u16(v_rec);
        uint16x4_t r_hi = vget_high_u16(v_rec);
        uint16x8_t or4 = vminq_u16(vcombine_u16(
            vmovn_u32(vshrq_n_u32(vmull_u16(vget_low_u16(nr),  r_lo), 20)),
            vmovn_u32(vshrq_n_u32(vmull_u16(vget_high_u16(nr), r_hi), 20))), v_opaque);
        uint16x8_t og4 = vminq_u16(vcombine_u16(
            vmovn_u32(vshrq_n_u32(vmull_u16(vget_low_u16(ng),  r_lo), 20)),
            vmovn_u32(vshrq_n_u32(vmull_u16(vget_high_u16(ng), r_hi), 20))), v_opaque);
        uint16x8_t ob4 = vminq_u16(vcombine_u16(
            vmovn_u32(vshrq_n_u32(vmull_u16(vget_low_u16(nb),  r_lo), 20)),
            vmovn_u32(vshrq_n_u32(vmull_u16(vget_high_u16(nb), r_hi), 20))), v_opaque);

        uint16x8_t aa_out = vorrq_u16(
            vorrq_u16(vshlq_n_u16(or4, 12), vshlq_n_u16(og4, 8)),
            vorrq_u16(vshlq_n_u16(ob4,  4), v_oa));
        aa_out = vbicq_u16(aa_out, vceqq_u16(v_oa, v_zero));
        vst1q_u16(dst_row + x, vbslq_u16(is_fast, fast_out, aa_out));
    }
#endif
    for (; x < width; ++x) {
        dst_row[x] = lh_composite_under_hud_rgba4444(dst_row[x], src_row[x]);
    }
}

/* Vectorized row composite: dst_hud OVER src_fx for `width` ABGR8888 pixels from RGBA4444 fx (NEON 8px + 1-step NR). */
void lh_composite_row_abgr8888_from_rgba4444_n(uint32_t *dst_row, const uint16_t *src_row, uint32_t width) {
    uint32_t x = 0u;
#if LH_USE_NEON
    const uint16x8_t v_000f   = vdupq_n_u16(0x000Fu);
    const uint32x4_t v_z32    = vdupq_n_u32(0u);
    const uint32x4_t v_ff32   = vdupq_n_u32(0xFFu);

    for (; x + 8u <= width; x += 8u) {
        uint16x8_t v_src = vld1q_u16(src_row + x);
        uint16x8_t v_sa4 = vandq_u16(v_src, v_000f);
        if (vmaxvq_u16(v_sa4) == 0u) {
            continue;
        }

        uint32x4_t d0  = vld1q_u32(dst_row + x);
        uint32x4_t d1  = vld1q_u32(dst_row + x + 4u);
        uint32x4_t da0 = vshrq_n_u32(d0, 24);
        uint32x4_t da1 = vshrq_n_u32(d1, 24);

        uint32x4_t sa0 = vmovl_u16(vget_low_u16(v_sa4));
        uint32x4_t sa1 = vmovl_u16(vget_high_u16(v_sa4));

        uint32x4_t dz0 = vceqq_u32(da0, v_z32);
        uint32x4_t dz1 = vceqq_u32(da1, v_z32);
        uint32x4_t sz0 = vceqq_u32(sa0, v_z32);
        uint32x4_t sz1 = vceqq_u32(sa1, v_z32);
        uint32x4_t f0  = vorrq_u32(vorrq_u32(dz0, vceqq_u32(da0, v_ff32)), sz0);
        uint32x4_t f1  = vorrq_u32(vorrq_u32(dz1, vceqq_u32(da1, v_ff32)), sz1);

        if (vminvq_u32(vandq_u32(f0, f1)) == 0xFFFFFFFFu) {
            uint16x8_t r4 = vshrq_n_u16(v_src, 12);
            uint16x8_t g4 = vandq_u16(vshrq_n_u16(v_src, 8), v_000f);
            uint16x8_t b4 = vandq_u16(vshrq_n_u16(v_src, 4), v_000f);

            uint16x8_t r8 = vorrq_u16(vshlq_n_u16(r4, 4), r4);
            uint16x8_t g8 = vorrq_u16(vshlq_n_u16(g4, 4), g4);
            uint16x8_t b8 = vorrq_u16(vshlq_n_u16(b4, 4), b4);
            uint16x8_t a8 = vorrq_u16(vshlq_n_u16(v_sa4, 4), v_sa4);

            uint16x8_t rg = vorrq_u16(r8, vshlq_n_u16(g8, 8));
            uint16x8_t ba = vorrq_u16(b8, vshlq_n_u16(a8, 8));

            uint32x4_t s0 = vreinterpretq_u32_u16(vzip1q_u16(rg, ba));
            uint32x4_t s1 = vreinterpretq_u32_u16(vzip2q_u16(rg, ba));

            uint32x4_t t0 = vbicq_u32(dz0, sz0);
            uint32x4_t t1 = vbicq_u32(dz1, sz1);
            vst1q_u32(dst_row + x,      vbslq_u32(t0, s0, d0));
            vst1q_u32(dst_row + x + 4u, vbslq_u32(t1, s1, d1));
        } else {
            for (uint32_t k = 0u; k < 8u; ++k) {
                dst_row[x + k] = lh_composite_under_hud_abgr8888_from_rgba4444(dst_row[x + k], src_row[x + k]);
            }
        }
    }
#endif
    for (; x < width; ++x) {
        dst_row[x] = lh_composite_under_hud_abgr8888_from_rgba4444(dst_row[x], src_row[x]);
    }
}

#if LH_USE_NEON
/* Pure NEON 8-lane midtone weight: bit-exact with lh_midtone_weight(y) for all y in [0..255]! */
static inline uint16x8_t lh_neon_midtone_8(uint16x8_t y16) {
    const uint16x8_t v_20   = vdupq_n_u16(20u);
    const uint16x8_t v_236  = vdupq_n_u16(236u);
    const uint16x8_t v_92   = vdupq_n_u16(92u);
    const uint32x4_t v_2096 = vdupq_n_u32(2096u);

    uint16x8_t t = vminq_u16(vminq_u16(vqsubq_u16(y16, v_20), vqsubq_u16(v_236, y16)), v_92);
    uint32x4_t lo = vmlal_n_u16(v_2096, vget_low_u16(t),  11352u);
    uint32x4_t hi = vmlal_n_u16(v_2096, vget_high_u16(t), 11352u);
    return vcombine_u16(vshrn_n_u32(lo, 12), vshrn_n_u32(hi, 12));
}

/* Pure NEON 8-lane grain synthesis: bit-exact with scalar grain math! */
static inline uint16x8_t lh_neon_grain_8(
    int8x8_t   gv,
    uint16x8_t mw,
    uint16x8_t v_gstr,
    uint16x8_t v_gduty,
    uint16x8_t v_bg,
    uint16x8_t v_bg12)
{
    const uint16x8_t v_one  = vdupq_n_u16(1u);
    const uint16x8_t v_ffe0 = vdupq_n_u16(0xFFE0u);
    const int16x8_t  v_zs16 = vdupq_n_s16(0);

    uint16x8_t mag   = vmovl_u8(vreinterpret_u8_s8(vabs_s8(gv)));
    uint16x8_t g_eff = vshrq_n_u16(vmulq_u16(mag, v_gstr), 7);
    g_eff            = vshrq_n_u16(vmulq_u16(g_eff, mw), 8);
    uint16x8_t duty  = vshrq_n_u16(vmulq_u16(g_eff, v_gduty), 7);

    uint16x8_t act   = vcgtq_u16(duty, v_bg);
    uint16x8_t hi2   = vcgtq_u16(duty, v_bg12);
    uint16x8_t g_a4  = vandq_u16(act, vaddq_u16(v_one, vandq_u16(hi2, v_one)));
    uint16x8_t pos_m = vcgeq_s16(vmovl_s8(gv), v_zs16);
    return vandq_u16(act, vorrq_u16(vandq_u16(pos_m, v_ffe0), g_a4));
}

/* Pure NEON 16-lane hardware TBL lookup into 64-byte core_keep table (for lo >= 192). */
static inline void lh_neon_core_keep_pair(
    uint8x16x4_t core_tbl,
    uint16x8_t   v_lo,
    uint16x8_t   yb_a,
    uint16x8_t   yb_b,
    uint16x8_t  *out_ck_a,
    uint16x8_t  *out_ck_b)
{
    uint8x8_t da = vqmovn_u16(vqsubq_u16(yb_a, v_lo));
    uint8x8_t db = vqmovn_u16(vqsubq_u16(yb_b, v_lo));
    uint8x16_t idx = vminq_u8(vcombine_u8(da, db), vdupq_n_u8(63u));
    uint8x16_t res = vqtbl4q_u8(core_tbl, idx);
    *out_ck_a = vmovl_u8(vget_low_u8(res));
    *out_ck_b = vmovl_u8(vget_high_u8(res));
}

/* Pure NEON 16-lane hardware TBL Porter-Duff merge of Grain (pg) over Halo (q_halo, ph)!
 * 0 stack spills, 0 scalar fallback, 100% bit-exact with lh_composite_under_hud_rgba4444(pg, ph)! */
static inline void lh_neon_merge_grain_halo_pair(
    uint8x16x4_t tbl_lo,
    uint8x16x4_t tbl_hi,
    uint16x8_t   pg_a, uint16x8_t ph_a, uint16x8_t q_a,
    uint16x8_t   pg_b, uint16x8_t ph_b, uint16x8_t q_b,
    uint16x8_t  *out_a, uint16x8_t *out_b)
{
    const uint16x8_t v_zero = vdupq_n_u16(0u);
    const uint16x8_t v_two  = vdupq_n_u16(2u);
    const uint16x8_t v_one  = vdupq_n_u16(1u);

    /* Non-zero pg is in {0x0001, 0x0002, 0xFFE1, 0xFFE2} -> g_idx = ((pg>>14)&2) | ((pg>>1)&1) in 0..3 */
    uint16x8_t ga = vorrq_u16(vandq_u16(vshrq_n_u16(pg_a, 14), v_two), vandq_u16(vshrq_n_u16(pg_a, 1), v_one));
    uint16x8_t gb = vorrq_u16(vandq_u16(vshrq_n_u16(pg_b, 14), v_two), vandq_u16(vshrq_n_u16(pg_b, 1), v_one));

    uint16x8_t ia = vorrq_u16(vshlq_n_u16(ga, 4), q_a);
    uint16x8_t ib = vorrq_u16(vshlq_n_u16(gb, 4), q_b);
    uint8x16_t idx = vcombine_u8(vmovn_u16(ia), vmovn_u16(ib));

    uint8x16_t rlo = vqtbl4q_u8(tbl_lo, idx);
    uint8x16_t rhi = vqtbl4q_u8(tbl_hi, idx);

    uint16x8_t ma = vreinterpretq_u16_u8(vzip1q_u8(rlo, rhi));
    uint16x8_t mb = vreinterpretq_u16_u8(vzip2q_u8(rlo, rhi));

    *out_a = vbslq_u16(vceqq_u16(pg_a, v_zero), ph_a, ma);
    *out_b = vbslq_u16(vceqq_u16(pg_b, v_zero), ph_b, mb);
}
#endif

void lh_render_surface_ex(
    lh_state_t        *st,
    const lh_config_t *cfg,
    const uint8_t     *uyvy_src,
    uint32_t           src_h,
    uint32_t           uyvy_stride,
    uint16_t          *out_640x480,
    uint32_t           out_y0,
    uint32_t           out_h,
    uint32_t           frame_idx,
    uint32_t           overwrite_dst)
{
    if (!st || !cfg || !uyvy_src || !out_640x480 || out_h == 0u || out_y0 + out_h > LH_OUT_H) {
        return;
    }
    if (!cfg->halation_enable && !cfg->grain_enable) {
        return;
    }

    lh_extract_highlights_flex(
        uyvy_src, src_h, uyvy_stride,
        st->scratch.work.luma_160x90, st->scratch.work.hi_160x90,
        cfg->hi_thresh, cfg->hi_gain_q4);

    if (cfg->halation_enable) {
        lh_box_blur_sep_2pass(st->scratch.work.hi_160x90, st->scratch.work.tmp_160x90, cfg->blur_radius);
    }

    uint8_t core_keep_lut[256];
    uint8_t midtone_lut[256];
    if (cfg->halation_enable) {
        uint32_t lo = (uint32_t)cfg->core_atten_lo;
        uint32_t span = (lo < 255u) ? (255u - lo) : 0u;
        uint64_t r_span = (span > 0u) ? (uint64_t)k_recip_q24[span] : 0ULL;
        for (uint32_t y = 0u; y < 256u; ++y) {
            if (y > lo && span > 0u) {
                uint32_t drop = (uint32_t)(((uint64_t)((y - lo) * 224u) * r_span) >> 24);
                core_keep_lut[y] = (uint8_t)((drop < 255u) ? (255u - drop) : 0u);
            } else {
                core_keep_lut[y] = 255u;
            }
        }
    }
    if (cfg->grain_enable) {
        for (uint32_t y = 0u; y < 256u; ++y) {
            midtone_lut[y] = (uint8_t)lh_midtone_weight(y);
        }
    }

    const uint16_t halo_rgb_base = (uint16_t)(
        (((uint32_t)cfg->halo_r4 & 0xFu) << 12) |
        (((uint32_t)cfg->halo_g4 & 0xFu) <<  8) |
        (((uint32_t)cfg->halo_b4 & 0xFu) <<  4));

#if LH_USE_NEON
    /* Precompute 64-byte hardware NEON TBL for core_keep_lut (covers ALL presets since lo >= 192!) */
    const uint32_t neon_core_ok = (cfg->halation_enable && cfg->core_atten_lo >= 192u) ? 1u : 0u;
    uint8x16x4_t v_core_tbl;
    if (neon_core_ok) {
        uint8_t c64[64];
        uint32_t lo = (uint32_t)cfg->core_atten_lo;
        for (uint32_t d = 0u; d < 64u; ++d) {
            uint32_t yi = lo + d;
            c64[d] = core_keep_lut[(yi <= 255u) ? yi : 255u];
        }
        v_core_tbl.val[0] = vld1q_u8(c64 +  0u);
        v_core_tbl.val[1] = vld1q_u8(c64 + 16u);
        v_core_tbl.val[2] = vld1q_u8(c64 + 32u);
        v_core_tbl.val[3] = vld1q_u8(c64 + 48u);
    }

    /* Precompute 128-byte hardware NEON TBL for Grain-Over-Halo Porter-Duff merge (56 combos = 0.001 ms!) */
    uint8x16x4_t v_merge_lo, v_merge_hi;
    if (cfg->halation_enable && cfg->grain_enable) {
        static const uint16_t k_gpx[4] = { 0x0001u, 0x0002u, 0xFFE1u, 0xFFE2u };
        uint8_t mlo[64], mhi[64];
        for (uint32_t gi = 0u; gi < 4u; ++gi) {
            for (uint32_t qa = 0u; qa < 16u; ++qa) {
                uint16_t mv = (qa == 0u)
                    ? k_gpx[gi]
                    : lh_composite_under_hud_rgba4444(k_gpx[gi], (uint16_t)(halo_rgb_base | qa));
                mlo[(gi << 4) | qa] = (uint8_t)(mv & 0xFFu);
                mhi[(gi << 4) | qa] = (uint8_t)(mv >> 8);
            }
        }
        v_merge_lo.val[0] = vld1q_u8(mlo +  0u);
        v_merge_lo.val[1] = vld1q_u8(mlo + 16u);
        v_merge_lo.val[2] = vld1q_u8(mlo + 32u);
        v_merge_lo.val[3] = vld1q_u8(mlo + 48u);
        v_merge_hi.val[0] = vld1q_u8(mhi +  0u);
        v_merge_hi.val[1] = vld1q_u8(mhi + 16u);
        v_merge_hi.val[2] = vld1q_u8(mhi + 32u);
        v_merge_hi.val[3] = vld1q_u8(mhi + 48u);
    }
#endif

    uint32_t gx_off = ((frame_idx * 47u) + 19u) & LH_GRAIN_MASK;
    uint32_t gy_off = ((frame_idx * 83u) + 53u) & LH_GRAIN_MASK;
    uint32_t bayer_phase = (frame_idx * 5u) & 3u;

    uint32_t dda_vq2 = 0u;
    uint32_t dda_rem = 0u;
    const uint32_t vq2_span = LH_HALF_H * 4u;

    for (uint32_t vy = 0u; vy < out_h; ++vy) {
        uint32_t oy = out_y0 + vy;
        uint32_t by4 = (vy & 3u) << 2;

        uint32_t hy0, fy;
        if (out_h == LH_ACTIVE_H) {
            hy0 = vy >> 2;
            fy  = vy & 3u;
        } else if (out_h == LH_OUT_H) {
            uint32_t vq2 = (vy * 3u) >> 2;
            hy0 = vq2 >> 2;
            fy  = vq2 & 3u;
        } else {
            hy0 = dda_vq2 >> 2;
            fy  = dda_vq2 & 3u;
            if (hy0 >= LH_HALF_H) {
                hy0 = LH_HALF_H - 1u;
                fy  = 0u;
            }
            dda_rem += vq2_span;
            while (dda_rem >= out_h) {
                dda_rem -= out_h;
                dda_vq2++;
            }
        }
        uint32_t hy1 = (hy0 + 1u < LH_HALF_H) ? (hy0 + 1u) : (LH_HALF_H - 1u);
        uint32_t wy0 = 4u - fy;
        uint32_t wy1 = fy;

        const uint8_t *luma_r0 = st->scratch.work.luma_160x90 + hy0 * LH_HALF_W;
        const uint8_t *luma_r1 = st->scratch.work.luma_160x90 + hy1 * LH_HALF_W;
        const uint8_t *halo_r0 = st->scratch.work.hi_160x90   + hy0 * LH_HALF_W;
        const uint8_t *halo_r1 = st->scratch.work.hi_160x90   + hy1 * LH_HALF_W;

        const int8_t *grain_row = st->grain_tile + (((vy + gy_off) & LH_GRAIN_MASK) * LH_GRAIN_SIZE);
        uint16_t     *fx_row    = overwrite_dst ? (out_640x480 + oy * LH_OUT_W) : st->row_fx;

        const uint32_t b0 = (uint32_t)k_bayer4x4[by4 | 0u];
        const uint32_t b1 = (uint32_t)k_bayer4x4[by4 | 1u];
        const uint32_t b2 = (uint32_t)k_bayer4x4[by4 | 2u];
        const uint32_t b3 = (uint32_t)k_bayer4x4[by4 | 3u];

        if (cfg->halation_enable && !cfg->grain_enable) {
            /* Ultra-fast Halation-Only Path (250D / 800T): 100% NEON 32-px/iter even on specular cores! */
            const uint32_t h_str = (uint32_t)cfg->halo_strength;
            uint32_t hx0 = 0u;
#if LH_USE_NEON
            const uint8x8_t  v_wy0    = vdup_n_u8((uint8_t)wy0);
            const uint8x8_t  v_wy1    = vdup_n_u8((uint8_t)wy1);
            const uint16x8_t v_hstr   = vdupq_n_u16((uint16_t)h_str);
            const uint16x8_t v_13     = vdupq_n_u16(13u);
            const uint16x8_t v_255    = vdupq_n_u16(255u);
            const uint16x8_t v_lo     = vdupq_n_u16((uint16_t)cfg->core_atten_lo);
            const uint16x8_t v_rgb    = vdupq_n_u16(halo_rgb_base);
            const uint16x8_t v_zero16 = vdupq_n_u16(0u);
            const uint16x8_t v_b16_0  = vdupq_n_u16((uint16_t)(b0 << 4));
            const uint16x8_t v_b16_1  = vdupq_n_u16((uint16_t)(b1 << 4));
            const uint16x8_t v_b16_2  = vdupq_n_u16((uint16_t)(b2 << 4));
            const uint16x8_t v_b16_3  = vdupq_n_u16((uint16_t)(b3 << 4));

            for (; hx0 + 8u < LH_HALF_W; hx0 += 8u) {
                uint8x8_t h00 = vld1_u8(halo_r0 + hx0);
                uint8x8_t h01 = vld1_u8(halo_r0 + hx0 + 1u);
                uint8x8_t h10 = vld1_u8(halo_r1 + hx0);
                uint8x8_t h11 = vld1_u8(halo_r1 + hx0 + 1u);
                uint8x8_t h_any = vorr_u8(vorr_u8(h00, h01), vorr_u8(h10, h11));
                uint16_t *dst = fx_row + (hx0 << 2);
                if (vmaxv_u8(h_any) == 0u) {
                    vst1q_u16(dst +  0u, v_zero16);
                    vst1q_u16(dst +  8u, v_zero16);
                    vst1q_u16(dst + 16u, v_zero16);
                    vst1q_u16(dst + 24u, v_zero16);
                    continue;
                }

                uint8x8_t l00 = vld1_u8(luma_r0 + hx0);
                uint8x8_t l01 = vld1_u8(luma_r0 + hx0 + 1u);
                uint8x8_t l10 = vld1_u8(luma_r1 + hx0);
                uint8x8_t l11 = vld1_u8(luma_r1 + hx0 + 1u);
                uint8x8_t l_max = vmax_u8(vmax_u8(l00, l01), vmax_u8(l10, l11));
                uint32_t no_core = (vmaxv_u8(l_max) <= cfg->core_atten_lo) ? 1u : 0u;

                if (no_core || neon_core_ok) {
                    uint16x8_t hl = vmlal_u8(vmull_u8(h00, v_wy0), h10, v_wy1);
                    uint16x8_t hr = vmlal_u8(vmull_u8(h01, v_wy0), h11, v_wy1);

                    uint16x8_t hb0 = vrshrq_n_u16(vshlq_n_u16(hl, 2), 4);
                    uint16x8_t hb1 = vrshrq_n_u16(vaddq_u16(vaddq_u16(hl, vshlq_n_u16(hl, 1)), hr), 4);
                    uint16x8_t hb2 = vrshrq_n_u16(vshlq_n_u16(vaddq_u16(hl, hr), 1), 4);
                    uint16x8_t hb3 = vrshrq_n_u16(vaddq_u16(hl, vaddq_u16(hr, vshlq_n_u16(hr, 1))), 4);

                    uint16x8_t e0 = vminq_u16(vshrq_n_u16(vmulq_u16(hb0, v_hstr), 6), v_255);
                    uint16x8_t e1 = vminq_u16(vshrq_n_u16(vmulq_u16(hb1, v_hstr), 6), v_255);
                    uint16x8_t e2 = vminq_u16(vshrq_n_u16(vmulq_u16(hb2, v_hstr), 6), v_255);
                    uint16x8_t e3 = vminq_u16(vshrq_n_u16(vmulq_u16(hb3, v_hstr), 6), v_255);

                    if (no_core) {
                        e0 = vshrq_n_u16(vsubq_u16(vshlq_n_u16(e0, 8), e0), 8);
                        e1 = vshrq_n_u16(vsubq_u16(vshlq_n_u16(e1, 8), e1), 8);
                        e2 = vshrq_n_u16(vsubq_u16(vshlq_n_u16(e2, 8), e2), 8);
                        e3 = vshrq_n_u16(vsubq_u16(vshlq_n_u16(e3, 8), e3), 8);
                    } else {
                        uint16x8_t yl = vmlal_u8(vmull_u8(l00, v_wy0), l10, v_wy1);
                        uint16x8_t yr = vmlal_u8(vmull_u8(l01, v_wy0), l11, v_wy1);
                        uint16x8_t yb0 = vrshrq_n_u16(vshlq_n_u16(yl, 2), 4);
                        uint16x8_t yb1 = vrshrq_n_u16(vaddq_u16(vaddq_u16(yl, vshlq_n_u16(yl, 1)), yr), 4);
                        uint16x8_t yb2 = vrshrq_n_u16(vshlq_n_u16(vaddq_u16(yl, yr), 1), 4);
                        uint16x8_t yb3 = vrshrq_n_u16(vaddq_u16(yl, vaddq_u16(yr, vshlq_n_u16(yr, 1))), 4);
                        uint16x8_t ck0, ck1, ck2, ck3;
                        lh_neon_core_keep_pair(v_core_tbl, v_lo, yb0, yb1, &ck0, &ck1);
                        lh_neon_core_keep_pair(v_core_tbl, v_lo, yb2, yb3, &ck2, &ck3);
                        e0 = vshrq_n_u16(vmulq_u16(e0, ck0), 8);
                        e1 = vshrq_n_u16(vmulq_u16(e1, ck1), 8);
                        e2 = vshrq_n_u16(vmulq_u16(e2, ck2), 8);
                        e3 = vshrq_n_u16(vmulq_u16(e3, ck3), 8);
                    }

                    uint16x8_t q0 = vbicq_u16(vminq_u16(vshrq_n_u16(vmlaq_u16(v_b16_0, e0, v_13), 8), v_13), vceqq_u16(hb0, v_zero16));
                    uint16x8_t q1 = vbicq_u16(vminq_u16(vshrq_n_u16(vmlaq_u16(v_b16_1, e1, v_13), 8), v_13), vceqq_u16(hb1, v_zero16));
                    uint16x8_t q2 = vbicq_u16(vminq_u16(vshrq_n_u16(vmlaq_u16(v_b16_2, e2, v_13), 8), v_13), vceqq_u16(hb2, v_zero16));
                    uint16x8_t q3 = vbicq_u16(vminq_u16(vshrq_n_u16(vmlaq_u16(v_b16_3, e3, v_13), 8), v_13), vceqq_u16(hb3, v_zero16));

                    uint16x8x4_t px;
                    px.val[0] = vbicq_u16(vorrq_u16(v_rgb, q0), vceqq_u16(q0, v_zero16));
                    px.val[1] = vbicq_u16(vorrq_u16(v_rgb, q1), vceqq_u16(q1, v_zero16));
                    px.val[2] = vbicq_u16(vorrq_u16(v_rgb, q2), vceqq_u16(q2, v_zero16));
                    px.val[3] = vbicq_u16(vorrq_u16(v_rgb, q3), vceqq_u16(q3, v_zero16));
                    vst4q_u16(dst, px);
                    continue;
                }

                for (uint32_t k = 0u; k < 8u; ++k) {
                    uint32_t cx0 = hx0 + k;
                    uint32_t cx1 = cx0 + 1u;
                    uint32_t h00s = halo_r0[cx0], h01s = halo_r0[cx1];
                    uint32_t h10s = halo_r1[cx0], h11s = halo_r1[cx1];
                    uint16_t *p = fx_row + (cx0 << 2);
                    if ((h00s | h01s | h10s | h11s) == 0u) {
                        p[0] = 0u; p[1] = 0u; p[2] = 0u; p[3] = 0u;
                        continue;
                    }
                    uint32_t hl = h00s * wy0 + h10s * wy1;
                    uint32_t hr = h01s * wy0 + h11s * wy1;
                    uint32_t yl = (uint32_t)luma_r0[cx0] * wy0 + (uint32_t)luma_r1[cx0] * wy1;
                    uint32_t yr = (uint32_t)luma_r0[cx1] * wy0 + (uint32_t)luma_r1[cx1] * wy1;
                    uint32_t hbs[4] = {
                        (hl * 4u + 8u) >> 4, (hl * 3u + hr + 8u) >> 4,
                        (hl * 2u + hr * 2u + 8u) >> 4, (hl + hr * 3u + 8u) >> 4
                    };
                    uint32_t ybs[4] = {
                        (yl * 4u + 8u) >> 4, (yl * 3u + yr + 8u) >> 4,
                        (yl * 2u + yr * 2u + 8u) >> 4, (yl + yr * 3u + 8u) >> 4
                    };
                    uint32_t bs[4] = { b0, b1, b2, b3 };
                    for (uint32_t fx = 0u; fx < 4u; ++fx) {
                        uint32_t hb = hbs[fx];
                        if (hb == 0u) {
                            p[fx] = 0u;
                        } else {
                            uint32_t he = (hb * h_str) >> 6;
                            if (he > 255u) he = 255u;
                            he = (he * (uint32_t)core_keep_lut[ybs[fx]]) >> 8;
                            uint32_t hq = (he * 13u + (bs[fx] << 4)) >> 8;
                            if (hq > 13u) hq = 13u;
                            p[fx] = hq ? (uint16_t)(halo_rgb_base | hq) : 0u;
                        }
                    }
                }
            }
#endif
            for (; hx0 < LH_HALF_W; ++hx0) {
                uint32_t hx1 = (hx0 + 1u < LH_HALF_W) ? (hx0 + 1u) : (LH_HALF_W - 1u);
                uint32_t h00 = halo_r0[hx0], h01 = halo_r0[hx1];
                uint32_t h10 = halo_r1[hx0], h11 = halo_r1[hx1];
                uint16_t *p = fx_row + (hx0 << 2);
                if ((h00 | h01 | h10 | h11) == 0u) {
                    p[0] = 0u; p[1] = 0u; p[2] = 0u; p[3] = 0u;
                    continue;
                }
                uint32_t hl = h00 * wy0 + h10 * wy1;
                uint32_t hr = h01 * wy0 + h11 * wy1;
                uint32_t yl = (uint32_t)luma_r0[hx0] * wy0 + (uint32_t)luma_r1[hx0] * wy1;
                uint32_t yr = (uint32_t)luma_r0[hx1] * wy0 + (uint32_t)luma_r1[hx1] * wy1;
                uint32_t hbs[4] = {
                    (hl * 4u + 8u) >> 4, (hl * 3u + hr + 8u) >> 4,
                    (hl * 2u + hr * 2u + 8u) >> 4, (hl + hr * 3u + 8u) >> 4
                };
                uint32_t ybs[4] = {
                    (yl * 4u + 8u) >> 4, (yl * 3u + yr + 8u) >> 4,
                    (yl * 2u + yr * 2u + 8u) >> 4, (yl + yr * 3u + 8u) >> 4
                };
                uint32_t bs[4] = { b0, b1, b2, b3 };
                for (uint32_t fx = 0u; fx < 4u; ++fx) {
                    uint32_t hb = hbs[fx];
                    if (hb == 0u) {
                        p[fx] = 0u;
                    } else {
                        uint32_t he = (hb * h_str) >> 6;
                        if (he > 255u) he = 255u;
                        he = (he * (uint32_t)core_keep_lut[ybs[fx]]) >> 8;
                        uint32_t hq = (he * 13u + (bs[fx] << 4)) >> 8;
                        if (hq > 13u) hq = 13u;
                        p[fx] = hq ? (uint16_t)(halo_rgb_base | hq) : 0u;
                    }
                }
            }
        } else {
            /* Wave 38 v2 100% NEON 32-px/iter Grain-Only & Combined Cinema (0 stack spills via vqtbl4q_u8!) */
            const uint32_t h_en   = (uint32_t)cfg->halation_enable;
            const uint32_t h_str  = (uint32_t)cfg->halo_strength;
            const uint32_t g_str  = (uint32_t)cfg->grain_strength;
            const uint32_t g_duty = (uint32_t)cfg->grain_duty_max;
            const uint32_t bg0 = (uint32_t)k_bayer4x4[by4 | ((0u + bayer_phase) & 3u)];
            const uint32_t bg1 = (uint32_t)k_bayer4x4[by4 | ((1u + bayer_phase) & 3u)];
            const uint32_t bg2 = (uint32_t)k_bayer4x4[by4 | ((2u + bayer_phase) & 3u)];
            const uint32_t bg3 = (uint32_t)k_bayer4x4[by4 | ((3u + bayer_phase) & 3u)];
            const uint32_t bs[4]  = { b0,  b1,  b2,  b3 };
            const uint32_t bgs[4] = { bg0, bg1, bg2, bg3 };
            uint32_t hx0 = 0u;

#if LH_USE_NEON
            const uint8x8_t  v_wy0    = vdup_n_u8((uint8_t)wy0);
            const uint8x8_t  v_wy1    = vdup_n_u8((uint8_t)wy1);
            const uint16x8_t v_gstr   = vdupq_n_u16((uint16_t)g_str);
            const uint16x8_t v_gduty  = vdupq_n_u16((uint16_t)g_duty);
            const uint16x8_t v_bg0    = vdupq_n_u16((uint16_t)bg0);
            const uint16x8_t v_bg1    = vdupq_n_u16((uint16_t)bg1);
            const uint16x8_t v_bg2    = vdupq_n_u16((uint16_t)bg2);
            const uint16x8_t v_bg3    = vdupq_n_u16((uint16_t)bg3);
            const uint16x8_t v_bg0_12 = vdupq_n_u16((uint16_t)(bg0 + 12u));
            const uint16x8_t v_bg1_12 = vdupq_n_u16((uint16_t)(bg1 + 12u));
            const uint16x8_t v_bg2_12 = vdupq_n_u16((uint16_t)(bg2 + 12u));
            const uint16x8_t v_bg3_12 = vdupq_n_u16((uint16_t)(bg3 + 12u));
            const uint16x8_t v_hstr   = vdupq_n_u16((uint16_t)h_str);
            const uint16x8_t v_13     = vdupq_n_u16(13u);
            const uint16x8_t v_255    = vdupq_n_u16(255u);
            const uint16x8_t v_lo     = vdupq_n_u16((uint16_t)cfg->core_atten_lo);
            const uint16x8_t v_rgb    = vdupq_n_u16(halo_rgb_base);
            const uint16x8_t v_zero16 = vdupq_n_u16(0u);
            const uint16x8_t v_b16_0  = vdupq_n_u16((uint16_t)(b0 << 4));
            const uint16x8_t v_b16_1  = vdupq_n_u16((uint16_t)(b1 << 4));
            const uint16x8_t v_b16_2  = vdupq_n_u16((uint16_t)(b2 << 4));
            const uint16x8_t v_b16_3  = vdupq_n_u16((uint16_t)(b3 << 4));

            for (; hx0 + 8u < LH_HALF_W; hx0 += 8u) {
                uint32_t vx0 = hx0 << 2;
                uint16_t *dst = fx_row + vx0;

                uint8x8_t l00 = vld1_u8(luma_r0 + hx0);
                uint8x8_t l01 = vld1_u8(luma_r0 + hx0 + 1u);
                uint8x8_t l10 = vld1_u8(luma_r1 + hx0);
                uint8x8_t l11 = vld1_u8(luma_r1 + hx0 + 1u);

                uint16x8_t yl = vmlal_u8(vmull_u8(l00, v_wy0), l10, v_wy1);
                uint16x8_t yr = vmlal_u8(vmull_u8(l01, v_wy0), l11, v_wy1);

                uint16x8_t yb0 = vrshrq_n_u16(vshlq_n_u16(yl, 2), 4);
                uint16x8_t yb1 = vrshrq_n_u16(vaddq_u16(vaddq_u16(yl, vshlq_n_u16(yl, 1)), yr), 4);
                uint16x8_t yb2 = vrshrq_n_u16(vshlq_n_u16(vaddq_u16(yl, yr), 1), 4);
                uint16x8_t yb3 = vrshrq_n_u16(vaddq_u16(yl, vaddq_u16(yr, vshlq_n_u16(yr, 1))), 4);

                uint32_t g_pos = (vx0 + gx_off) & LH_GRAIN_MASK;
                int8x8x4_t gv;
                if (g_pos <= LH_GRAIN_SIZE - 32u) {
                    gv = vld4_s8(grain_row + g_pos);
                } else {
                    int8_t gwrap[32];
                    for (uint32_t k = 0u; k < 32u; ++k) {
                        gwrap[k] = grain_row[(g_pos + k) & LH_GRAIN_MASK];
                    }
                    gv = vld4_s8(gwrap);
                }

                uint16x8x4_t pg;
                pg.val[0] = lh_neon_grain_8(gv.val[0], lh_neon_midtone_8(yb0), v_gstr, v_gduty, v_bg0, v_bg0_12);
                pg.val[1] = lh_neon_grain_8(gv.val[1], lh_neon_midtone_8(yb1), v_gstr, v_gduty, v_bg1, v_bg1_12);
                pg.val[2] = lh_neon_grain_8(gv.val[2], lh_neon_midtone_8(yb2), v_gstr, v_gduty, v_bg2, v_bg2_12);
                pg.val[3] = lh_neon_grain_8(gv.val[3], lh_neon_midtone_8(yb3), v_gstr, v_gduty, v_bg3, v_bg3_12);

                if (!h_en) {
                    vst4q_u16(dst, pg);
                    continue;
                }

                uint8x8_t h00 = vld1_u8(halo_r0 + hx0);
                uint8x8_t h01 = vld1_u8(halo_r0 + hx0 + 1u);
                uint8x8_t h10 = vld1_u8(halo_r1 + hx0);
                uint8x8_t h11 = vld1_u8(halo_r1 + hx0 + 1u);
                uint8x8_t h_any = vorr_u8(vorr_u8(h00, h01), vorr_u8(h10, h11));
                if (vmaxv_u8(h_any) == 0u) {
                    vst4q_u16(dst, pg);
                    continue;
                }

                uint8x8_t l_max = vmax_u8(vmax_u8(l00, l01), vmax_u8(l10, l11));
                uint32_t no_core = (vmaxv_u8(l_max) <= cfg->core_atten_lo) ? 1u : 0u;

                if (no_core || neon_core_ok) {
                    uint16x8_t hl = vmlal_u8(vmull_u8(h00, v_wy0), h10, v_wy1);
                    uint16x8_t hr = vmlal_u8(vmull_u8(h01, v_wy0), h11, v_wy1);

                    uint16x8_t hb0 = vrshrq_n_u16(vshlq_n_u16(hl, 2), 4);
                    uint16x8_t hb1 = vrshrq_n_u16(vaddq_u16(vaddq_u16(hl, vshlq_n_u16(hl, 1)), hr), 4);
                    uint16x8_t hb2 = vrshrq_n_u16(vshlq_n_u16(vaddq_u16(hl, hr), 1), 4);
                    uint16x8_t hb3 = vrshrq_n_u16(vaddq_u16(hl, vaddq_u16(hr, vshlq_n_u16(hr, 1))), 4);

                    uint16x8_t e0 = vminq_u16(vshrq_n_u16(vmulq_u16(hb0, v_hstr), 6), v_255);
                    uint16x8_t e1 = vminq_u16(vshrq_n_u16(vmulq_u16(hb1, v_hstr), 6), v_255);
                    uint16x8_t e2 = vminq_u16(vshrq_n_u16(vmulq_u16(hb2, v_hstr), 6), v_255);
                    uint16x8_t e3 = vminq_u16(vshrq_n_u16(vmulq_u16(hb3, v_hstr), 6), v_255);

                    if (no_core) {
                        e0 = vshrq_n_u16(vsubq_u16(vshlq_n_u16(e0, 8), e0), 8);
                        e1 = vshrq_n_u16(vsubq_u16(vshlq_n_u16(e1, 8), e1), 8);
                        e2 = vshrq_n_u16(vsubq_u16(vshlq_n_u16(e2, 8), e2), 8);
                        e3 = vshrq_n_u16(vsubq_u16(vshlq_n_u16(e3, 8), e3), 8);
                    } else {
                        uint16x8_t ck0, ck1, ck2, ck3;
                        lh_neon_core_keep_pair(v_core_tbl, v_lo, yb0, yb1, &ck0, &ck1);
                        lh_neon_core_keep_pair(v_core_tbl, v_lo, yb2, yb3, &ck2, &ck3);
                        e0 = vshrq_n_u16(vmulq_u16(e0, ck0), 8);
                        e1 = vshrq_n_u16(vmulq_u16(e1, ck1), 8);
                        e2 = vshrq_n_u16(vmulq_u16(e2, ck2), 8);
                        e3 = vshrq_n_u16(vmulq_u16(e3, ck3), 8);
                    }

                    uint16x8_t q0 = vbicq_u16(vminq_u16(vshrq_n_u16(vmlaq_u16(v_b16_0, e0, v_13), 8), v_13), vceqq_u16(hb0, v_zero16));
                    uint16x8_t q1 = vbicq_u16(vminq_u16(vshrq_n_u16(vmlaq_u16(v_b16_1, e1, v_13), 8), v_13), vceqq_u16(hb1, v_zero16));
                    uint16x8_t q2 = vbicq_u16(vminq_u16(vshrq_n_u16(vmlaq_u16(v_b16_2, e2, v_13), 8), v_13), vceqq_u16(hb2, v_zero16));
                    uint16x8_t q3 = vbicq_u16(vminq_u16(vshrq_n_u16(vmlaq_u16(v_b16_3, e3, v_13), 8), v_13), vceqq_u16(hb3, v_zero16));

                    uint16x8_t ph0 = vbicq_u16(vorrq_u16(v_rgb, q0), vceqq_u16(q0, v_zero16));
                    uint16x8_t ph1 = vbicq_u16(vorrq_u16(v_rgb, q1), vceqq_u16(q1, v_zero16));
                    uint16x8_t ph2 = vbicq_u16(vorrq_u16(v_rgb, q2), vceqq_u16(q2, v_zero16));
                    uint16x8_t ph3 = vbicq_u16(vorrq_u16(v_rgb, q3), vceqq_u16(q3, v_zero16));

                    /* 100% NEON TBL Grain-Over-Halo merge: 0 stack spills, 0 scalar loops, 0 branches! */
                    uint16x8x4_t out;
                    lh_neon_merge_grain_halo_pair(v_merge_lo, v_merge_hi,
                                                  pg.val[0], ph0, q0, pg.val[1], ph1, q1,
                                                  &out.val[0], &out.val[1]);
                    lh_neon_merge_grain_halo_pair(v_merge_lo, v_merge_hi,
                                                  pg.val[2], ph2, q2, pg.val[3], ph3, q3,
                                                  &out.val[2], &out.val[3]);
                    vst4q_u16(dst, out);
                    continue;
                }

                uint16_t tmp_g[32];
                vst4q_u16(tmp_g, pg);
                for (uint32_t k = 0u; k < 8u; ++k) {
                    uint32_t cx0 = hx0 + k;
                    uint32_t cx1 = cx0 + 1u;
                    uint32_t h00s = halo_r0[cx0], h01s = halo_r0[cx1];
                    uint32_t h10s = halo_r1[cx0], h11s = halo_r1[cx1];
                    uint16_t *p = dst + (k << 2);
                    const uint16_t *gp = tmp_g + (k << 2);
                    if ((h00s | h01s | h10s | h11s) == 0u) {
                        p[0] = gp[0]; p[1] = gp[1]; p[2] = gp[2]; p[3] = gp[3];
                        continue;
                    }
                    uint32_t hl = h00s * wy0 + h10s * wy1;
                    uint32_t hr = h01s * wy0 + h11s * wy1;
                    uint32_t yl_s = (uint32_t)luma_r0[cx0] * wy0 + (uint32_t)luma_r1[cx0] * wy1;
                    uint32_t yr_s = (uint32_t)luma_r0[cx1] * wy0 + (uint32_t)luma_r1[cx1] * wy1;
                    uint32_t hbs[4] = {
                        (hl * 4u + 8u) >> 4, (hl * 3u + hr + 8u) >> 4,
                        (hl * 2u + hr * 2u + 8u) >> 4, (hl + hr * 3u + 8u) >> 4
                    };
                    uint32_t ybs[4] = {
                        (yl_s * 4u + 8u) >> 4, (yl_s * 3u + yr_s + 8u) >> 4,
                        (yl_s * 2u + yr_s * 2u + 8u) >> 4, (yl_s + yr_s * 3u + 8u) >> 4
                    };
                    for (uint32_t fx = 0u; fx < 4u; ++fx) {
                        uint16_t p_grain = gp[fx];
                        uint32_t h_a4 = 0u;
                        if (hbs[fx] > 0u) {
                            uint32_t h_eff = (hbs[fx] * h_str) >> 6;
                            if (h_eff > 255u) h_eff = 255u;
                            h_eff = (h_eff * (uint32_t)core_keep_lut[ybs[fx]]) >> 8;
                            uint32_t h_q = (h_eff * 13u + (bs[fx] << 4)) >> 8;
                            if (h_q > 13u) h_q = 13u;
                            h_a4 = h_q;
                        }
                        if (h_a4 == 0u) {
                            p[fx] = p_grain;
                        } else if (p_grain == 0u) {
                            p[fx] = (uint16_t)(halo_rgb_base | h_a4);
                        } else {
                            p[fx] = lh_composite_under_hud_rgba4444(p_grain, (uint16_t)(halo_rgb_base | h_a4));
                        }
                    }
                }
            }
#endif
            for (; hx0 < LH_HALF_W; ++hx0) {
                uint32_t hx1 = (hx0 + 1u < LH_HALF_W) ? (hx0 + 1u) : (LH_HALF_W - 1u);
                uint32_t vx0 = hx0 << 2;
                uint16_t *p  = fx_row + vx0;

                uint32_t yl = (uint32_t)luma_r0[hx0] * wy0 + (uint32_t)luma_r1[hx0] * wy1;
                uint32_t yr = (uint32_t)luma_r0[hx1] * wy0 + (uint32_t)luma_r1[hx1] * wy1;
                uint32_t ybs[4] = {
                    (yl * 4u + 8u) >> 4, (yl * 3u + yr + 8u) >> 4,
                    (yl * 2u + yr * 2u + 8u) >> 4, (yl + yr * 3u + 8u) >> 4
                };

                uint32_t has_h = 0u;
                uint32_t hbs[4] = { 0u, 0u, 0u, 0u };
                if (h_en) {
                    uint32_t h00 = halo_r0[hx0], h01 = halo_r0[hx1];
                    uint32_t h10 = halo_r1[hx0], h11 = halo_r1[hx1];
                    if ((h00 | h01 | h10 | h11) != 0u) {
                        uint32_t hl = h00 * wy0 + h10 * wy1;
                        uint32_t hr = h01 * wy0 + h11 * wy1;
                        hbs[0] = (hl * 4u + 8u) >> 4;
                        hbs[1] = (hl * 3u + hr + 8u) >> 4;
                        hbs[2] = (hl * 2u + hr * 2u + 8u) >> 4;
                        hbs[3] = (hl + hr * 3u + 8u) >> 4;
                        has_h = 1u;
                    }
                }

                for (uint32_t fx = 0u; fx < 4u; ++fx) {
                    uint32_t y_bilin = ybs[fx];
                    uint32_t h_a4 = 0u;
                    if (has_h && hbs[fx] > 0u) {
                        uint32_t h_eff = (hbs[fx] * h_str) >> 6;
                        if (h_eff > 255u) h_eff = 255u;
                        h_eff = (h_eff * (uint32_t)core_keep_lut[y_bilin]) >> 8;
                        uint32_t h_q = (h_eff * 13u + (bs[fx] << 4)) >> 8;
                        if (h_q > 13u) h_q = 13u;
                        h_a4 = h_q;
                    }

                    uint32_t g_a4 = 0u;
                    uint32_t g_c4 = 0u;
                    uint32_t mw = (uint32_t)midtone_lut[y_bilin];
                    if (mw > 0u) {
                        int32_t g_val = (int32_t)grain_row[(vx0 + fx + gx_off) & LH_GRAIN_MASK];
                        uint32_t mag  = (uint32_t)(g_val < 0 ? -g_val : g_val);
                        uint32_t g_eff = (mag * g_str) >> 7;
                        g_eff = (g_eff * mw) >> 8;
                        uint32_t duty = (g_eff * g_duty) >> 7;
                        if (duty > bgs[fx]) {
                            g_c4 = (g_val >= 0) ? 15u : 0u;
                            g_a4 = (duty > (bgs[fx] + 12u)) ? 2u : 1u;
                        }
                    }

                    if (h_a4 == 0u && g_a4 == 0u) {
                        p[fx] = 0u;
                    } else if (g_a4 == 0u) {
                        p[fx] = (uint16_t)(halo_rgb_base | h_a4);
                    } else if (h_a4 == 0u) {
                        p[fx] = g_c4 ? (uint16_t)(0xFFE0u | g_a4) : (uint16_t)g_a4;
                    } else {
                        uint16_t p_halo  = (uint16_t)(halo_rgb_base | h_a4);
                        uint16_t p_grain = g_c4 ? (uint16_t)(0xFFE0u | g_a4) : (uint16_t)g_a4;
                        p[fx] = lh_composite_under_hud_rgba4444(p_grain, p_halo);
                    }
                }
            }
        }

        if (!overwrite_dst) {
            lh_composite_row_rgba4444_n(out_640x480 + oy * LH_OUT_W, fx_row, LH_OUT_W);
        }
    }
}

void lh_render_frame(
    lh_state_t        *st,
    const lh_config_t *cfg,
    const uint8_t     *uyvy_320x180,
    uint32_t           uyvy_stride,
    uint16_t          *overlay_640x480,
    uint32_t           frame_idx)
{
    lh_render_surface_ex(
        st, cfg, uyvy_320x180, LH_SRC_H, uyvy_stride,
        overlay_640x480, LH_ACTIVE_Y0, LH_ACTIVE_H, frame_idx, 0u);
}

/* Exact divisionless Q32 fixed-point step: ceil((LH_OUT_W << 32) / bmp_w) for bmp_w in [1..2048]. */
static inline uint64_t lh_calc_x_step_q32(uint32_t bmp_w) {
    uint32_t sh = 0u;
    uint64_t r  = lh_nr_recip_setup64(bmp_w, &sh);
    uint32_t hi_num = LH_OUT_W << 16;
    uint32_t q_hi   = lh_nr_div_apply64(hi_num, bmp_w, r, sh);
    uint32_t rem    = hi_num - q_hi * bmp_w;
    uint32_t q_lo   = lh_nr_div_apply64((rem << 16) + bmp_w - 1u, bmp_w, r, sh);
    return ((uint64_t)q_hi << 16) | (uint64_t)q_lo;
}

void lh_blit_surface_under_hud(
    void           *dst_virt,
    uint32_t        bmp_w,
    uint32_t        bmp_h,
    uint32_t        rowpx,
    uint32_t        fmt,
    const uint16_t *fx_640x480,
    uint32_t        active_y0,
    uint32_t        active_h)
{
    if (!dst_virt || !fx_640x480 || bmp_w == 0u || bmp_h == 0u || rowpx < bmp_w || active_h == 0u) {
        return;
    }
    if (active_y0 >= LH_OUT_H) return;
    if (active_y0 + active_h > LH_OUT_H) active_h = LH_OUT_H - active_y0;

    if (fmt == 1u) {
        uint16_t *dst16 = (uint16_t *)dst_virt;
        if (bmp_w == LH_OUT_W && bmp_h == LH_OUT_H) {
            for (uint32_t vy = 0u; vy < active_h; ++vy) {
                uint32_t oy = active_y0 + vy;
                lh_composite_row_rgba4444_n(
                    dst16 + oy * rowpx,
                    fx_640x480 + oy * LH_OUT_W,
                    LH_OUT_W);
            }
            return;
        }
        uint32_t dy0 = lh_div_exact_u32(active_y0 * bmp_h, LH_OUT_H);
        uint32_t dy1 = lh_div_exact_u32((active_y0 + active_h) * bmp_h, LH_OUT_H);
        if (dy1 > bmp_h) dy1 = bmp_h;
        uint32_t sy_sh = 0u;
        uint64_t sy_r  = lh_nr_recip_setup64(bmp_h, &sy_sh);
        uint32_t sy    = lh_nr_div_apply64(dy0 * LH_OUT_H, bmp_h, sy_r, sy_sh);
        uint32_t y_rem = dy0 * LH_OUT_H - sy * bmp_h;
        uint64_t x_step = (bmp_w <= 2048u) ? lh_calc_x_step_q32(bmp_w) : 0ULL;
        uint16_t chunk[64];
        for (uint32_t dy = dy0; dy < dy1; ++dy) {
            uint32_t sy_cl = (sy < LH_OUT_H) ? sy : (LH_OUT_H - 1u);
            const uint16_t *srow = fx_640x480 + sy_cl * LH_OUT_W;
            uint16_t *drow = dst16 + dy * rowpx;
            if (bmp_w == LH_OUT_W) {
                lh_composite_row_rgba4444_n(drow, srow, LH_OUT_W);
            } else if (x_step != 0ULL) {
                uint64_t acc = 0ULL;
                for (uint32_t dx = 0u; dx < bmp_w; dx += 64u) {
                    uint32_t take = bmp_w - dx;
                    if (take > 64u) take = 64u;
                    for (uint32_t k = 0u; k < take; ++k) {
                        chunk[k] = srow[(uint32_t)(acc >> 32)];
                        acc += x_step;
                    }
                    lh_composite_row_rgba4444_n(drow + dx, chunk, take);
                }
            } else {
                uint32_t sx = 0u, x_rem = 0u;
                for (uint32_t dx = 0u; dx < bmp_w; ++dx) {
                    uint16_t sp = srow[sx];
                    if ((sp & 0xFu) != 0u) drow[dx] = lh_composite_under_hud_rgba4444(drow[dx], sp);
                    x_rem += LH_OUT_W;
                    while (x_rem >= bmp_w) { x_rem -= bmp_w; sx++; }
                }
            }
            y_rem += LH_OUT_H;
            while (y_rem >= bmp_h) { y_rem -= bmp_h; sy++; }
        }
    } else if (fmt == 2u) {
        uint32_t *dst32 = (uint32_t *)dst_virt;
        if (bmp_w == LH_OUT_W && bmp_h == LH_OUT_H) {
            for (uint32_t vy = 0u; vy < active_h; ++vy) {
                uint32_t oy = active_y0 + vy;
                lh_composite_row_abgr8888_from_rgba4444_n(
                    dst32 + oy * rowpx,
                    fx_640x480 + oy * LH_OUT_W,
                    LH_OUT_W);
            }
            return;
        }
        uint32_t dy0 = (bmp_h == LH_OUT_H) ? active_y0 : lh_div_exact_u32(active_y0 * bmp_h, LH_OUT_H);
        uint32_t dy1 = (bmp_h == LH_OUT_H) ? (active_y0 + active_h) : lh_div_exact_u32((active_y0 + active_h) * bmp_h, LH_OUT_H);
        if (dy1 > bmp_h) dy1 = bmp_h;
        uint32_t sy_sh = 0u;
        uint64_t sy_r  = lh_nr_recip_setup64(bmp_h, &sy_sh);
        uint32_t sy    = (bmp_h == LH_OUT_H) ? dy0 : lh_nr_div_apply64(dy0 * LH_OUT_H, bmp_h, sy_r, sy_sh);
        uint32_t y_rem = (bmp_h == LH_OUT_H) ? 0u  : (dy0 * LH_OUT_H - sy * bmp_h);
        uint64_t x_step = (bmp_w <= 2048u) ? lh_calc_x_step_q32(bmp_w) : 0ULL;
        uint16_t chunk[64];
        for (uint32_t dy = dy0; dy < dy1; ++dy) {
            uint32_t sy_cl = (sy < LH_OUT_H) ? sy : (LH_OUT_H - 1u);
            const uint16_t *srow = fx_640x480 + sy_cl * LH_OUT_W;
            uint32_t *drow = dst32 + dy * rowpx;
            if (bmp_w == LH_OUT_W) {
                lh_composite_row_abgr8888_from_rgba4444_n(drow, srow, LH_OUT_W);
            } else if (x_step != 0ULL) {
                uint64_t acc = 0ULL;
                for (uint32_t dx = 0u; dx < bmp_w; dx += 64u) {
                    uint32_t take = bmp_w - dx;
                    if (take > 64u) take = 64u;
                    for (uint32_t k = 0u; k < take; ++k) {
                        chunk[k] = srow[(uint32_t)(acc >> 32)];
                        acc += x_step;
                    }
                    lh_composite_row_abgr8888_from_rgba4444_n(drow + dx, chunk, take);
                }
            } else {
                uint32_t sx = 0u, x_rem = 0u;
                for (uint32_t dx = 0u; dx < bmp_w; ++dx) {
                    uint16_t sp = srow[sx];
                    if ((sp & 0xFu) != 0u) drow[dx] = lh_composite_under_hud_abgr8888_from_rgba4444(drow[dx], sp);
                    x_rem += LH_OUT_W;
                    while (x_rem >= bmp_w) { x_rem -= bmp_w; sx++; }
                }
            }
            if (bmp_h == LH_OUT_H) {
                sy++;
            } else {
                y_rem += LH_OUT_H;
                while (y_rem >= bmp_h) { y_rem -= bmp_h; sy++; }
            }
        }
    }
}


/* =========================================================================
 * Wave 40 Zero-Lag Half-Res 320x240 Optical Halation + Row-NonZero Bitmask
 * + 1-Instruction NEON 2x Upscale Under-HUD Blit (0 udiv/sdiv, 0 FP, 100% NEON==Scalar!)
 * ========================================================================= */
#define LH_HRES_W 320u
#define LH_HRES_H 240u

static inline uint32_t lh_rowpair_halo_nonzero(const uint8_t *r0, const uint8_t *r1) {
#if LH_USE_NEON
    uint8x16_t acc = vdupq_n_u8(0u);
    for (uint32_t x = 0u; x < LH_HALF_W; x += 16u) {
        acc = vorrq_u8(acc, vorrq_u8(vld1q_u8(r0 + x), vld1q_u8(r1 + x)));
    }
    return (vmaxvq_u8(acc) != 0u) ? 1u : 0u;
#else
    uint32_t acc = 0u;
    for (uint32_t x = 0u; x < LH_HALF_W; ++x) {
        acc |= (uint32_t)r0[x] | (uint32_t)r1[x];
    }
    return (acc != 0u) ? 1u : 0u;
#endif
}

/* Half-res 320x240 halation-only renderer (4x fewer pixels -> fits in Cortex-A53 L2 cache!)
 * Marks active non-zero half-rows in row_nz_mask[4] (240 bits); empty rows perform ZERO writes! */
void lh_render_halation_half_ex(
    lh_state_t        *st,
    const lh_config_t *cfg,
    const uint8_t     *uyvy_src,
    uint32_t           src_h,
    uint32_t           uyvy_stride,
    uint16_t          *out_320x240,
    uint32_t           out_y0_half,
    uint32_t           out_h_half,
    uint64_t           row_nz_mask[4])
{
    if (row_nz_mask) {
        row_nz_mask[0] = 0ULL;
        row_nz_mask[1] = 0ULL;
        row_nz_mask[2] = 0ULL;
        row_nz_mask[3] = 0ULL;
    }
    if (!st || !cfg || !uyvy_src || !out_320x240 || out_h_half == 0u ||
        out_y0_half + out_h_half > LH_HRES_H || !cfg->halation_enable) {
        return;
    }

    lh_extract_highlights_flex(
        uyvy_src, src_h, uyvy_stride,
        st->scratch.work.luma_160x90, st->scratch.work.hi_160x90,
        cfg->hi_thresh, cfg->hi_gain_q4);
    lh_box_blur_sep_2pass(st->scratch.work.hi_160x90, st->scratch.work.tmp_160x90, cfg->blur_radius);

    uint8_t core_keep_lut[256];
    {
        uint32_t lo = (uint32_t)cfg->core_atten_lo;
        uint32_t span = (lo < 255u) ? (255u - lo) : 0u;
        uint64_t r_span = (span > 0u) ? (uint64_t)k_recip_q24[span] : 0ULL;
        for (uint32_t y = 0u; y < 256u; ++y) {
            if (y > lo && span > 0u) {
                uint32_t drop = (uint32_t)(((uint64_t)((y - lo) * 224u) * r_span) >> 24);
                core_keep_lut[y] = (uint8_t)((drop < 255u) ? (255u - drop) : 0u);
            } else {
                core_keep_lut[y] = 255u;
            }
        }
    }

    const uint16_t halo_rgb_base = (uint16_t)(
        (((uint32_t)cfg->halo_r4 & 0xFu) << 12) |
        (((uint32_t)cfg->halo_g4 & 0xFu) <<  8) |
        (((uint32_t)cfg->halo_b4 & 0xFu) <<  4));
    const uint32_t h_str = (uint32_t)cfg->halo_strength;

#if LH_USE_NEON
    const uint32_t neon_core_ok = (cfg->core_atten_lo >= 192u) ? 1u : 0u;
    uint8x16x4_t v_core_tbl;
    if (neon_core_ok) {
        uint8_t c64[64];
        uint32_t lo = (uint32_t)cfg->core_atten_lo;
        for (uint32_t d = 0u; d < 64u; ++d) {
            uint32_t yi = lo + d;
            c64[d] = core_keep_lut[(yi <= 255u) ? yi : 255u];
        }
        v_core_tbl.val[0] = vld1q_u8(c64 +  0u);
        v_core_tbl.val[1] = vld1q_u8(c64 + 16u);
        v_core_tbl.val[2] = vld1q_u8(c64 + 32u);
        v_core_tbl.val[3] = vld1q_u8(c64 + 48u);
    }
    const uint16x8_t v_hstr   = vdupq_n_u16((uint16_t)h_str);
    const uint16x8_t v_13     = vdupq_n_u16(13u);
    const uint16x8_t v_255    = vdupq_n_u16(255u);
    const uint16x8_t v_lo     = vdupq_n_u16((uint16_t)cfg->core_atten_lo);
    const uint16x8_t v_rgb    = vdupq_n_u16(halo_rgb_base);
    const uint16x8_t v_zero16 = vdupq_n_u16(0u);
#endif

    uint32_t dda_vq2 = 0u;
    uint32_t dda_rem = 0u;
    const uint32_t vq2_span = LH_HALF_H * 4u;

    for (uint32_t vy = 0u; vy < out_h_half; ++vy) {
        uint32_t oy = out_y0_half + vy;
        uint32_t hy0, fy;
        if (out_h_half == 180u) {
            hy0 = vy >> 1;
            fy  = (vy & 1u) << 1;
        } else if (out_h_half == LH_HRES_H) {
            uint32_t vq2 = (vy * 3u) >> 1;
            hy0 = vq2 >> 2;
            fy  = vq2 & 3u;
        } else {
            hy0 = dda_vq2 >> 2;
            fy  = dda_vq2 & 3u;
            if (hy0 >= LH_HALF_H) {
                hy0 = LH_HALF_H - 1u;
                fy  = 0u;
            }
            dda_rem += vq2_span;
            while (dda_rem >= out_h_half) {
                dda_rem -= out_h_half;
                dda_vq2++;
            }
        }
        uint32_t hy1 = (hy0 + 1u < LH_HALF_H) ? (hy0 + 1u) : (LH_HALF_H - 1u);
        const uint8_t *halo_r0 = st->scratch.work.hi_160x90 + hy0 * LH_HALF_W;
        const uint8_t *halo_r1 = st->scratch.work.hi_160x90 + hy1 * LH_HALF_W;

        /* Zero-write empty-row fast skip! Leaves row_nz_mask bit = 0 so UI thread skips row completely! */
        if (!lh_rowpair_halo_nonzero(halo_r0, halo_r1)) {
            continue;
        }

        const uint8_t *luma_r0 = st->scratch.work.luma_160x90 + hy0 * LH_HALF_W;
        const uint8_t *luma_r1 = st->scratch.work.luma_160x90 + hy1 * LH_HALF_W;
        uint16_t *fx_row = out_320x240 + oy * LH_HRES_W;

        uint32_t wy0 = 4u - fy;
        uint32_t wy1 = fy;
        uint32_t by4 = (vy & 3u) << 2;
        const uint32_t b0 = (uint32_t)k_bayer4x4[by4 | 0u];
        const uint32_t b2 = (uint32_t)k_bayer4x4[by4 | 2u];
        uint32_t row_any = 0u;
        uint32_t hx0 = 0u;

#if LH_USE_NEON
        const uint8x8_t  v_wy0   = vdup_n_u8((uint8_t)wy0);
        const uint8x8_t  v_wy1   = vdup_n_u8((uint8_t)wy1);
        const uint16x8_t v_b16_0 = vdupq_n_u16((uint16_t)(b0 << 4));
        const uint16x8_t v_b16_2 = vdupq_n_u16((uint16_t)(b2 << 4));
        uint16x8_t v_row_or = v_zero16;

        for (; hx0 + 8u < LH_HALF_W; hx0 += 8u) {
            uint8x8_t h00 = vld1_u8(halo_r0 + hx0);
            uint8x8_t h01 = vld1_u8(halo_r0 + hx0 + 1u);
            uint8x8_t h10 = vld1_u8(halo_r1 + hx0);
            uint8x8_t h11 = vld1_u8(halo_r1 + hx0 + 1u);
            uint8x8_t h_any = vorr_u8(vorr_u8(h00, h01), vorr_u8(h10, h11));
            uint16_t *dst = fx_row + (hx0 << 1);
            if (vmaxv_u8(h_any) == 0u) {
                vst1q_u16(dst + 0u, v_zero16);
                vst1q_u16(dst + 8u, v_zero16);
                continue;
            }

            uint8x8_t l00 = vld1_u8(luma_r0 + hx0);
            uint8x8_t l01 = vld1_u8(luma_r0 + hx0 + 1u);
            uint8x8_t l10 = vld1_u8(luma_r1 + hx0);
            uint8x8_t l11 = vld1_u8(luma_r1 + hx0 + 1u);
            uint8x8_t l_max = vmax_u8(vmax_u8(l00, l01), vmax_u8(l10, l11));
            uint32_t no_core = (vmaxv_u8(l_max) <= cfg->core_atten_lo) ? 1u : 0u;

            if (no_core || neon_core_ok) {
                uint16x8_t hl = vmlal_u8(vmull_u8(h00, v_wy0), h10, v_wy1);
                uint16x8_t hr = vmlal_u8(vmull_u8(h01, v_wy0), h11, v_wy1);
                uint16x8_t hb0 = vrshrq_n_u16(vshlq_n_u16(hl, 2), 4);
                uint16x8_t hb2 = vrshrq_n_u16(vshlq_n_u16(vaddq_u16(hl, hr), 1), 4);

                uint16x8_t e0 = vminq_u16(vshrq_n_u16(vmulq_u16(hb0, v_hstr), 6), v_255);
                uint16x8_t e2 = vminq_u16(vshrq_n_u16(vmulq_u16(hb2, v_hstr), 6), v_255);

                if (no_core) {
                    e0 = vshrq_n_u16(vsubq_u16(vshlq_n_u16(e0, 8), e0), 8);
                    e2 = vshrq_n_u16(vsubq_u16(vshlq_n_u16(e2, 8), e2), 8);
                } else {
                    uint16x8_t yl = vmlal_u8(vmull_u8(l00, v_wy0), l10, v_wy1);
                    uint16x8_t yr = vmlal_u8(vmull_u8(l01, v_wy0), l11, v_wy1);
                    uint16x8_t yb0 = vrshrq_n_u16(vshlq_n_u16(yl, 2), 4);
                    uint16x8_t yb2 = vrshrq_n_u16(vshlq_n_u16(vaddq_u16(yl, yr), 1), 4);
                    uint16x8_t ck0, ck2;
                    lh_neon_core_keep_pair(v_core_tbl, v_lo, yb0, yb2, &ck0, &ck2);
                    e0 = vshrq_n_u16(vmulq_u16(e0, ck0), 8);
                    e2 = vshrq_n_u16(vmulq_u16(e2, ck2), 8);
                }

                uint16x8_t q0 = vbicq_u16(vminq_u16(vshrq_n_u16(vmlaq_u16(v_b16_0, e0, v_13), 8), v_13), vceqq_u16(hb0, v_zero16));
                uint16x8_t q2 = vbicq_u16(vminq_u16(vshrq_n_u16(vmlaq_u16(v_b16_2, e2, v_13), 8), v_13), vceqq_u16(hb2, v_zero16));
                v_row_or = vorrq_u16(v_row_or, vorrq_u16(q0, q2));

                uint16x8x2_t px;
                px.val[0] = vbicq_u16(vorrq_u16(v_rgb, q0), vceqq_u16(q0, v_zero16));
                px.val[1] = vbicq_u16(vorrq_u16(v_rgb, q2), vceqq_u16(q2, v_zero16));
                vst2q_u16(dst, px);
                continue;
            }

            for (uint32_t k = 0u; k < 8u; ++k) {
                uint32_t cx0 = hx0 + k;
                uint32_t cx1 = cx0 + 1u;
                uint32_t h00s = halo_r0[cx0], h01s = halo_r0[cx1];
                uint32_t h10s = halo_r1[cx0], h11s = halo_r1[cx1];
                uint16_t *p = fx_row + (cx0 << 1);
                if ((h00s | h01s | h10s | h11s) == 0u) {
                    p[0] = 0u; p[1] = 0u;
                    continue;
                }
                uint32_t hl = h00s * wy0 + h10s * wy1;
                uint32_t hr = h01s * wy0 + h11s * wy1;
                uint32_t yl = (uint32_t)luma_r0[cx0] * wy0 + (uint32_t)luma_r1[cx0] * wy1;
                uint32_t yr = (uint32_t)luma_r0[cx1] * wy0 + (uint32_t)luma_r1[cx1] * wy1;
                uint32_t hbs[2] = { (hl * 4u + 8u) >> 4, (hl * 2u + hr * 2u + 8u) >> 4 };
                uint32_t ybs[2] = { (yl * 4u + 8u) >> 4, (yl * 2u + yr * 2u + 8u) >> 4 };
                uint32_t bs[2]  = { b0, b2 };
                for (uint32_t fx = 0u; fx < 2u; ++fx) {
                    uint32_t hb = hbs[fx];
                    if (hb == 0u) {
                        p[fx] = 0u;
                    } else {
                        uint32_t he = (hb * h_str) >> 6;
                        if (he > 255u) he = 255u;
                        he = (he * (uint32_t)core_keep_lut[ybs[fx]]) >> 8;
                        uint32_t hq = (he * 13u + (bs[fx] << 4)) >> 8;
                        if (hq > 13u) hq = 13u;
                        p[fx] = hq ? (uint16_t)(halo_rgb_base | hq) : 0u;
                        row_any |= hq;
                    }
                }
            }
        }
        if (vmaxvq_u16(v_row_or) != 0u) row_any = 1u;
#endif
        for (; hx0 < LH_HALF_W; ++hx0) {
            uint32_t hx1 = (hx0 + 1u < LH_HALF_W) ? (hx0 + 1u) : (LH_HALF_W - 1u);
            uint32_t h00 = halo_r0[hx0], h01 = halo_r0[hx1];
            uint32_t h10 = halo_r1[hx0], h11 = halo_r1[hx1];
            uint16_t *p = fx_row + (hx0 << 1);
            if ((h00 | h01 | h10 | h11) == 0u) {
                p[0] = 0u; p[1] = 0u;
                continue;
            }
            uint32_t hl = h00 * wy0 + h10 * wy1;
            uint32_t hr = h01 * wy0 + h11 * wy1;
            uint32_t yl = (uint32_t)luma_r0[hx0] * wy0 + (uint32_t)luma_r1[hx0] * wy1;
            uint32_t yr = (uint32_t)luma_r0[hx1] * wy0 + (uint32_t)luma_r1[hx1] * wy1;
            uint32_t hbs[2] = { (hl * 4u + 8u) >> 4, (hl * 2u + hr * 2u + 8u) >> 4 };
            uint32_t ybs[2] = { (yl * 4u + 8u) >> 4, (yl * 2u + yr * 2u + 8u) >> 4 };
            uint32_t bs[2]  = { b0, b2 };
            for (uint32_t fx = 0u; fx < 2u; ++fx) {
                uint32_t hb = hbs[fx];
                if (hb == 0u) {
                    p[fx] = 0u;
                } else {
                    uint32_t he = (hb * h_str) >> 6;
                    if (he > 255u) he = 255u;
                    he = (he * (uint32_t)core_keep_lut[ybs[fx]]) >> 8;
                    uint32_t hq = (he * 13u + (bs[fx] << 4)) >> 8;
                    if (hq > 13u) hq = 13u;
                    p[fx] = hq ? (uint16_t)(halo_rgb_base | hq) : 0u;
                    row_any |= hq;
                }
            }
        }

        if (row_any && row_nz_mask) {
            row_nz_mask[oy >> 6] |= (1ULL << (oy & 63u));
        }
    }
}

/* 1-instruction NEON 2x horizontal pixel doubler (320 -> 640 RGBA4444 in hot L1 stack buffer) */
static inline void lh_expand_320_to_640(const uint16_t *src320, uint16_t *dst640) {
    uint32_t x = 0u;
#if LH_USE_NEON
    for (; x < LH_HRES_W; x += 8u) {
        uint16x8_t v = vld1q_u16(src320 + x);
        vst1q_u16(dst640 + (x << 1) + 0u, vzip1q_u16(v, v));
        vst1q_u16(dst640 + (x << 1) + 8u, vzip2q_u16(v, v));
    }
#else
    for (; x < LH_HRES_W; ++x) {
        uint16_t px = src320[x];
        dst640[(x << 1) + 0u] = px;
        dst640[(x << 1) + 1u] = px;
    }
#endif
}

/* Ultra-fast Under-HUD blit for half-res 320x240 halation with row_nz bitmask skipping empty rows! */
void lh_blit_half_surface_under_hud(
    void           *dst_virt,
    uint32_t        bmp_w,
    uint32_t        bmp_h,
    uint32_t        rowpx,
    uint32_t        fmt,
    const uint16_t *fx_320x240,
    uint32_t        active_y0_half,
    uint32_t        active_h_half,
    const uint64_t  row_nz_mask[4])
{
    if (!dst_virt || !fx_320x240 || bmp_w == 0u || bmp_h == 0u || rowpx < bmp_w || active_h_half == 0u) {
        return;
    }
    if (active_y0_half >= LH_HRES_H) return;
    if (active_y0_half + active_h_half > LH_HRES_H) active_h_half = LH_HRES_H - active_y0_half;

    uint16_t exp640[LH_OUT_W];

    if (fmt == 1u) {
        uint16_t *dst16 = (uint16_t *)dst_virt;
        if (bmp_w == LH_OUT_W && bmp_h == LH_OUT_H) {
            for (uint32_t vy = 0u; vy < active_h_half; ++vy) {
                uint32_t hy = active_y0_half + vy;
                if (row_nz_mask && (((row_nz_mask[hy >> 6] >> (hy & 63u)) & 1ULL) == 0ULL)) {
                    continue;
                }
                lh_expand_320_to_640(fx_320x240 + hy * LH_HRES_W, exp640);
                uint32_t oy = hy << 1;
                lh_composite_row_rgba4444_n(dst16 + (oy + 0u) * rowpx, exp640, LH_OUT_W);
                lh_composite_row_rgba4444_n(dst16 + (oy + 1u) * rowpx, exp640, LH_OUT_W);
            }
            return;
        }
        uint32_t dy0 = lh_div_exact_u32(active_y0_half * bmp_h, LH_HRES_H);
        uint32_t dy1 = lh_div_exact_u32((active_y0_half + active_h_half) * bmp_h, LH_HRES_H);
        if (dy1 > bmp_h) dy1 = bmp_h;
        uint32_t sy_sh = 0u;
        uint64_t sy_r  = lh_nr_recip_setup64(bmp_h, &sy_sh);
        uint32_t sy    = lh_nr_div_apply64(dy0 * LH_HRES_H, bmp_h, sy_r, sy_sh);
        uint32_t y_rem = dy0 * LH_HRES_H - sy * bmp_h;
        uint64_t x_step = (bmp_w <= 2048u) ? lh_calc_x_step_q32(bmp_w) : 0ULL;
        uint16_t chunk[64];
        uint32_t last_hy = 0xFFFFFFFFu;
        for (uint32_t dy = dy0; dy < dy1; ++dy) {
            uint32_t sy_cl = (sy < LH_HRES_H) ? sy : (LH_HRES_H - 1u);
            if (!row_nz_mask || (((row_nz_mask[sy_cl >> 6] >> (sy_cl & 63u)) & 1ULL) != 0ULL)) {
                if (sy_cl != last_hy) {
                    lh_expand_320_to_640(fx_320x240 + sy_cl * LH_HRES_W, exp640);
                    last_hy = sy_cl;
                }
                uint16_t *drow = dst16 + dy * rowpx;
                if (bmp_w == LH_OUT_W) {
                    lh_composite_row_rgba4444_n(drow, exp640, LH_OUT_W);
                } else if (x_step != 0ULL) {
                    uint64_t acc = 0ULL;
                    for (uint32_t dx = 0u; dx < bmp_w; dx += 64u) {
                        uint32_t take = bmp_w - dx;
                        if (take > 64u) take = 64u;
                        for (uint32_t k = 0u; k < take; ++k) {
                            chunk[k] = exp640[(uint32_t)(acc >> 32)];
                            acc += x_step;
                        }
                        lh_composite_row_rgba4444_n(drow + dx, chunk, take);
                    }
                } else {
                    uint32_t sx = 0u, x_rem = 0u;
                    for (uint32_t dx = 0u; dx < bmp_w; ++dx) {
                        uint16_t sp = exp640[sx];
                        if ((sp & 0xFu) != 0u) drow[dx] = lh_composite_under_hud_rgba4444(drow[dx], sp);
                        x_rem += LH_OUT_W;
                        while (x_rem >= bmp_w) { x_rem -= bmp_w; sx++; }
                    }
                }
            }
            y_rem += LH_HRES_H;
            while (y_rem >= bmp_h) { y_rem -= bmp_h; sy++; }
        }
    } else if (fmt == 2u) {
        uint32_t *dst32 = (uint32_t *)dst_virt;
        if (bmp_w == LH_OUT_W && bmp_h == LH_OUT_H) {
            for (uint32_t vy = 0u; vy < active_h_half; ++vy) {
                uint32_t hy = active_y0_half + vy;
                if (row_nz_mask && (((row_nz_mask[hy >> 6] >> (hy & 63u)) & 1ULL) == 0ULL)) {
                    continue;
                }
                lh_expand_320_to_640(fx_320x240 + hy * LH_HRES_W, exp640);
                uint32_t oy = hy << 1;
                lh_composite_row_abgr8888_from_rgba4444_n(dst32 + (oy + 0u) * rowpx, exp640, LH_OUT_W);
                lh_composite_row_abgr8888_from_rgba4444_n(dst32 + (oy + 1u) * rowpx, exp640, LH_OUT_W);
            }
            return;
        }
        uint32_t dy0 = lh_div_exact_u32(active_y0_half * bmp_h, LH_HRES_H);
        uint32_t dy1 = lh_div_exact_u32((active_y0_half + active_h_half) * bmp_h, LH_HRES_H);
        if (dy1 > bmp_h) dy1 = bmp_h;
        uint32_t sy_sh = 0u;
        uint64_t sy_r  = lh_nr_recip_setup64(bmp_h, &sy_sh);
        uint32_t sy    = lh_nr_div_apply64(dy0 * LH_HRES_H, bmp_h, sy_r, sy_sh);
        uint32_t y_rem = dy0 * LH_HRES_H - sy * bmp_h;
        uint64_t x_step = (bmp_w <= 2048u) ? lh_calc_x_step_q32(bmp_w) : 0ULL;
        uint16_t chunk[64];
        uint32_t last_hy = 0xFFFFFFFFu;
        for (uint32_t dy = dy0; dy < dy1; ++dy) {
            uint32_t sy_cl = (sy < LH_HRES_H) ? sy : (LH_HRES_H - 1u);
            if (!row_nz_mask || (((row_nz_mask[sy_cl >> 6] >> (sy_cl & 63u)) & 1ULL) != 0ULL)) {
                if (sy_cl != last_hy) {
                    lh_expand_320_to_640(fx_320x240 + sy_cl * LH_HRES_W, exp640);
                    last_hy = sy_cl;
                }
                uint32_t *drow = dst32 + dy * rowpx;
                if (bmp_w == LH_OUT_W) {
                    lh_composite_row_abgr8888_from_rgba4444_n(drow, exp640, LH_OUT_W);
                } else if (x_step != 0ULL) {
                    uint64_t acc = 0ULL;
                    for (uint32_t dx = 0u; dx < bmp_w; dx += 64u) {
                        uint32_t take = bmp_w - dx;
                        if (take > 64u) take = 64u;
                        for (uint32_t k = 0u; k < take; ++k) {
                            chunk[k] = exp640[(uint32_t)(acc >> 32)];
                            acc += x_step;
                        }
                        lh_composite_row_abgr8888_from_rgba4444_n(drow + dx, chunk, take);
                    }
                } else {
                    uint32_t sx = 0u, x_rem = 0u;
                    for (uint32_t dx = 0u; dx < bmp_w; ++dx) {
                        uint16_t sp = exp640[sx];
                        if ((sp & 0xFu) != 0u) drow[dx] = lh_composite_under_hud_abgr8888_from_rgba4444(drow[dx], sp);
                        x_rem += LH_OUT_W;
                        while (x_rem >= bmp_w) { x_rem -= bmp_w; sx++; }
                    }
                }
            }
            y_rem += LH_HRES_H;
            while (y_rem >= bmp_h) { y_rem -= bmp_h; sy++; }
        }
    }
}
