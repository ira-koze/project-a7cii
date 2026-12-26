/*
 * ghost_overlay_neon.c — Pure-Integer ARM64 Cortex-A53 NEON SIMD Engine for `ghost_overlay_c2_v1`
 *                        (Continuity Ghost / Onion-Skin Overlay + Split-Wipe 50/50
 *                        + Edge-Diff Alignment + Live Center 16x16 Spot IRE / Stop Meter).
 *
 * Target: Sony ILCE-7CM2 (a7C II, Ver. 2.01) — ARMv8.0 Cortex-A53
 * Invariants:
 *   - 0 floating-point arithmetic (0 fadd/fmul/fdiv/scvtf/fcvt!)
 *   - 0 ADRP, 0 ARMv8.1 LSE, 0 .data/.bss/.got, 0 libc heap
 *   - 100% bit-exact parity between ARM64 NEON (`__ARM_NEON`) and scalar (`GHOST_FORCE_SCALAR`)!
 */
#include "ghost_overlay_core.h"

#if (defined(__ARM_NEON) || defined(__ARM_NEON__)) && !defined(GHOST_FORCE_SCALAR)
#include <arm_neon.h>
#define GHOST_USE_NEON 1
#else
#define GHOST_USE_NEON 0
#endif

/* 4x4 ordered Bayer threshold matrix (0..15) for smooth RGBA4444 alpha & 4-bit color dithering */
static const gh_u8 k_ghost_bayer4x4[16] = {
     0u,  8u,  2u, 10u,
    12u,  4u, 14u,  6u,
     3u, 11u,  1u,  9u,
    15u,  7u, 13u,  5u
};

/*
 * Exact Sony S-Log3 IRE (0..109%) -> Stop delta (tenths of EV, clamped -4.0..+5.0 ST) LUT.
 * Derived directly from official Sony S-Log3 inverse transfer function anchored so:
 *   - IRE 41% (18% middle grey) ==   0 (0.0 ST exact!)
 *   - IRE  0% (deep black)      == -40 (-4.0 ST)
 *   - IRE 94% (S-Log3 clip)     == +50 (+5.0 ST + CLIP!)
 * Strictly monotonic, 110 bytes read-only, 0 floating-point operations at runtime!
 */
static const gh_i8 k_slog3_ire_to_stop_x10[110] = {
    -40, -40, -40, -40, -40, -40, -40, -40, -40, -40, -40,
    -40, -40, -39, -37, -35, -33, -32, -30, -28, -27, -25,
    -24, -23, -21, -20, -18, -17, -16, -15, -13, -12, -11,
    -10,  -8,  -7,  -6,  -5,  -4,  -2,  -1,   0,   1,   2,
      3,   5,   6,   7,   8,   9,  10,  12,  13,  14,  15,
     16,  17,  18,  19,  21,  22,  23,  24,  25,  26,  27,
     28,  30,  31,  32,  33,  34,  35,  36,  37,  39,  40,
     41,  42,  43,  44,  45,  46,  47,  49,  50,  50,  50,
     50,  50,  50,  50,  50,  50,  50,  50,  50,  50,  50,
     50,  50,  50,  50,  50,  50,  50,  50,  50,  50,  50
};

/* Compact 5x7 uppercase + digit + cinema punctuation font (0 ADRP, freestanding) */
static const gh_u8 k_ghost_font5x7[46][7] = {
    { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00 }, /*  0: ' ' */
    { 0x0E, 0x11, 0x13, 0x15, 0x19, 0x11, 0x0E }, /*  1: '0' */
    { 0x04, 0x0C, 0x04, 0x04, 0x04, 0x04, 0x0E }, /*  2: '1' */
    { 0x0E, 0x11, 0x01, 0x06, 0x08, 0x10, 0x1F }, /*  3: '2' */
    { 0x0E, 0x11, 0x01, 0x06, 0x01, 0x11, 0x0E }, /*  4: '3' */
    { 0x02, 0x06, 0x0A, 0x12, 0x1F, 0x02, 0x02 }, /*  5: '4' */
    { 0x1F, 0x10, 0x1E, 0x01, 0x01, 0x11, 0x0E }, /*  6: '5' */
    { 0x06, 0x08, 0x10, 0x1E, 0x11, 0x11, 0x0E }, /*  7: '6' */
    { 0x1F, 0x01, 0x02, 0x04, 0x08, 0x08, 0x08 }, /*  8: '7' */
    { 0x0E, 0x11, 0x11, 0x0E, 0x11, 0x11, 0x0E }, /*  9: '8' */
    { 0x0E, 0x11, 0x11, 0x0F, 0x01, 0x02, 0x0C }, /* 10: '9' */
    { 0x0E, 0x11, 0x11, 0x1F, 0x11, 0x11, 0x11 }, /* 11: 'A' */
    { 0x1E, 0x11, 0x11, 0x1E, 0x11, 0x11, 0x1E }, /* 12: 'B' */
    { 0x0E, 0x11, 0x10, 0x10, 0x10, 0x11, 0x0E }, /* 13: 'C' */
    { 0x1E, 0x11, 0x11, 0x11, 0x11, 0x11, 0x1E }, /* 14: 'D' */
    { 0x1F, 0x10, 0x10, 0x1E, 0x10, 0x10, 0x1F }, /* 15: 'E' */
    { 0x1F, 0x10, 0x10, 0x1E, 0x10, 0x10, 0x10 }, /* 16: 'F' */
    { 0x0E, 0x11, 0x10, 0x17, 0x11, 0x11, 0x0F }, /* 17: 'G' */
    { 0x11, 0x11, 0x11, 0x1F, 0x11, 0x11, 0x11 }, /* 18: 'H' */
    { 0x0E, 0x04, 0x04, 0x04, 0x04, 0x04, 0x0E }, /* 19: 'I' */
    { 0x07, 0x02, 0x02, 0x02, 0x12, 0x12, 0x0C }, /* 20: 'J' */
    { 0x11, 0x12, 0x14, 0x18, 0x14, 0x12, 0x11 }, /* 21: 'K' */
    { 0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x1F }, /* 22: 'L' */
    { 0x11, 0x1B, 0x15, 0x15, 0x11, 0x11, 0x11 }, /* 23: 'M' */
    { 0x11, 0x19, 0x15, 0x13, 0x11, 0x11, 0x11 }, /* 24: 'N' */
    { 0x0E, 0x11, 0x11, 0x11, 0x11, 0x11, 0x0E }, /* 25: 'O' */
    { 0x1E, 0x11, 0x11, 0x1E, 0x10, 0x10, 0x10 }, /* 26: 'P' */
    { 0x0E, 0x11, 0x11, 0x11, 0x15, 0x12, 0x0D }, /* 27: 'Q' */
    { 0x1E, 0x11, 0x11, 0x1E, 0x14, 0x12, 0x11 }, /* 28: 'R' */
    { 0x0E, 0x11, 0x10, 0x0E, 0x01, 0x11, 0x0E }, /* 29: 'S' */
    { 0x1F, 0x04, 0x04, 0x04, 0x04, 0x04, 0x04 }, /* 30: 'T' */
    { 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x0E }, /* 31: 'U' */
    { 0x11, 0x11, 0x11, 0x11, 0x11, 0x0A, 0x04 }, /* 32: 'V' */
    { 0x11, 0x11, 0x11, 0x15, 0x15, 0x1B, 0x11 }, /* 33: 'W' */
    { 0x11, 0x11, 0x0A, 0x04, 0x0A, 0x11, 0x11 }, /* 34: 'X' */
    { 0x11, 0x11, 0x0A, 0x04, 0x04, 0x04, 0x04 }, /* 35: 'Y' */
    { 0x1F, 0x01, 0x02, 0x04, 0x08, 0x10, 0x1F }, /* 36: 'Z' */
    { 0x00, 0x00, 0x00, 0x00, 0x00, 0x06, 0x06 }, /* 37: '.' */
    { 0x00, 0x06, 0x06, 0x00, 0x06, 0x06, 0x00 }, /* 38: ':' */
    { 0x01, 0x02, 0x02, 0x04, 0x08, 0x08, 0x10 }, /* 39: '/' */
    { 0x00, 0x00, 0x00, 0x1F, 0x00, 0x00, 0x00 }, /* 40: '-' */
    { 0x00, 0x04, 0x04, 0x1F, 0x04, 0x04, 0x00 }, /* 41: '+' */
    { 0x00, 0x00, 0x06, 0x06, 0x00, 0x00, 0x00 }, /* 42: '*' / middle dot */
    { 0x19, 0x1A, 0x02, 0x04, 0x08, 0x0B, 0x13 }, /* 43: '%' */
    { 0x04, 0x04, 0x04, 0x04, 0x04, 0x00, 0x04 }, /* 44: '!' */
    { 0x04, 0x04, 0x04, 0x04, 0x04, 0x04, 0x04 }  /* 45: '|' */
};

static inline gh_u32 ghost_glyph_idx(char ch) {
    gh_u8 c = (gh_u8)ch;
    if (c >= (gh_u8)'0' && c <= (gh_u8)'9') return 1u + (gh_u32)(c - (gh_u8)'0');
    if (c >= (gh_u8)'A' && c <= (gh_u8)'Z') return 11u + (gh_u32)(c - (gh_u8)'A');
    if (c >= (gh_u8)'a' && c <= (gh_u8)'z') return 11u + (gh_u32)(c - (gh_u8)'a');
    if (c == (gh_u8)'.') return 37u;
    if (c == (gh_u8)':') return 38u;
    if (c == (gh_u8)'/') return 39u;
    if (c == (gh_u8)'-') return 40u;
    if (c == (gh_u8)'+') return 41u;
    if (c == (gh_u8)'*' || c == 0xB7u) return 42u;
    if (c == (gh_u8)'%') return 43u;
    if (c == (gh_u8)'!') return 44u;
    if (c == (gh_u8)'|') return 45u;
    return 0u;
}

static inline gh_u32 ghost_next_glyph(const char *s, gh_u32 *pos) {
    gh_u32 i = *pos;
    gh_u8 b0 = (gh_u8)s[i];
    if (b0 == 0u) return 0xFFFFFFFFu;
    if (b0 == 0xC2u && (gh_u8)s[i + 1u] == 0xB7u) {
        *pos = i + 2u;
        return 42u; /* UTF-8 middle dot '·' */
    }
    *pos = i + 1u;
    return ghost_glyph_idx((char)b0);
}

static inline gh_i32 ghost_rshr_s16_7(gh_i32 v) {
    /* Exact bit-for-bit mirror of ARM64 NEON `srshr` by 7: floor((v + 64) / 128) */
    return (v >= 0) ? ((v + 64) >> 7) : -(((-v) + 63) >> 7);
}

static inline gh_u8 ghost_clamp_u8(gh_i32 v) {
    if (v < 0) return 0u;
    if (v > 255) return 255u;
    return (gh_u8)v;
}

gh_u32 ghost_y8_to_ire(gh_u32 y8) {
    if (y8 <= 16u) return 0u;
    if (y8 >= 255u) return 109u;
    gh_u32 ire = ((y8 - 16u) * 100u + 109u) / 219u;
    return (ire > 109u) ? 109u : ire;
}

gh_i32 ghost_slog3_ire_to_stop_x10(gh_u32 ire) {
    if (ire >= 110u) ire = 109u;
    return (gh_i32)k_slog3_ire_to_stop_x10[ire];
}

void ghost_format_spot_pill_text(gh_u32 ire, gh_i32 stop_x10, gh_u32 clip, char out_text[36]) {
    if (!out_text) return;
    if (ire > 109u) ire = 109u;
    if (stop_x10 < GHOST_STOP_MIN_X10) stop_x10 = GHOST_STOP_MIN_X10;
    if (stop_x10 > GHOST_STOP_MAX_X10) stop_x10 = GHOST_STOP_MAX_X10;

    gh_u32 p = 0u;
    out_text[p++] = 'S'; out_text[p++] = 'P'; out_text[p++] = 'O'; out_text[p++] = 'T'; out_text[p++] = ' ';
    if (ire >= 100u) {
        out_text[p++] = (char)('0' + (ire / 100u));
        out_text[p++] = (char)('0' + ((ire / 10u) % 10u));
        out_text[p++] = (char)('0' + (ire % 10u));
    } else if (ire >= 10u) {
        out_text[p++] = (char)('0' + (ire / 10u));
        out_text[p++] = (char)('0' + (ire % 10u));
    } else {
        out_text[p++] = (char)('0' + ire);
    }
    out_text[p++] = ' '; out_text[p++] = 'I'; out_text[p++] = 'R'; out_text[p++] = 'E';
    out_text[p++] = ' '; out_text[p++] = (char)0xC2u; out_text[p++] = (char)0xB7u; out_text[p++] = ' ';

    gh_u32 mag;
    if (stop_x10 < 0) {
        out_text[p++] = '-';
        mag = (gh_u32)(-stop_x10);
    } else if (stop_x10 > 0) {
        out_text[p++] = '+';
        mag = (gh_u32)stop_x10;
    } else {
        mag = 0u;
    }
    out_text[p++] = (char)('0' + (mag / 10u));
    out_text[p++] = '.';
    out_text[p++] = (char)('0' + (mag % 10u));
    out_text[p++] = ' '; out_text[p++] = 'S'; out_text[p++] = 'T';

    if (clip != 0u && p + 6u < 36u) {
        out_text[p++] = ' '; out_text[p++] = 'C'; out_text[p++] = 'L';
        out_text[p++] = 'I'; out_text[p++] = 'P'; out_text[p++] = '!';
    }
    out_text[p] = '\0';
}

/* =========================================================================
 * Stage 1: ARM64 NEON UYVY8 -> Planar RGB8 + Y8 (BT.709 Q7, Bit-Exact!)
 * ========================================================================= */
void ghost_uyvy_decode_planar(
    const gh_u8 *uyvy, gh_u32 src_h, gh_u32 stride,
    gh_u8 *out_r, gh_u8 *out_g, gh_u8 *out_b, gh_u8 *out_y)
{
    if (!uyvy || !out_r || !out_g || !out_b || !out_y || src_h == 0u || src_h > GHOST_SRC_MAX_H) {
        return;
    }
    for (gh_u32 y = 0u; y < src_h; ++y) {
        const gh_u8 *srow = uyvy + y * stride;
        gh_u8 *dr = out_r + y * GHOST_SRC_W;
        gh_u8 *dg = out_g + y * GHOST_SRC_W;
        gh_u8 *db = out_b + y * GHOST_SRC_W;
        gh_u8 *dy = out_y + y * GHOST_SRC_W;

        gh_u32 x = 0u;
#if GHOST_USE_NEON
        const int16x8_t v_128 = vdupq_n_s16(128);
        /* Process 16 pixels (32 bytes UYVY = 8 [U, Y0, V, Y1] quads) per NEON loop */
        for (; x + 16u <= GHOST_SRC_W; x += 16u) {
            uint8x8x4_t q = vld4_u8(srow + x * 2u);
            /* q.val[0]=U[0..7], q.val[1]=Y0[0..7], q.val[2]=V[0..7], q.val[3]=Y1[0..7] */
            int16x8_t du = vsubq_s16(vreinterpretq_s16_u16(vmovl_u8(q.val[0])), v_128);
            int16x8_t dv = vsubq_s16(vreinterpretq_s16_u16(vmovl_u8(q.val[2])), v_128);

            /* BT.709 Q7 integer offsets (fit strictly in s16 [-30464..+30464], 0 overflow!) */
            int16x8_t cr = vrshrq_n_s16(vmulq_n_s16(dv, 202), 7);
            int16x8_t cg = vrshrq_n_s16(vsubq_s16(vdupq_n_s16(0),
                                                  vaddq_s16(vmulq_n_s16(du, 24), vmulq_n_s16(dv, 60))), 7);
            int16x8_t cb = vrshrq_n_s16(vmulq_n_s16(du, 238), 7);

            int16x8_t y0 = vreinterpretq_s16_u16(vmovl_u8(q.val[1]));
            int16x8_t y1 = vreinterpretq_s16_u16(vmovl_u8(q.val[3]));

            uint8x8_t r0 = vqmovun_s16(vaddq_s16(y0, cr));
            uint8x8_t r1 = vqmovun_s16(vaddq_s16(y1, cr));
            uint8x8_t g0 = vqmovun_s16(vaddq_s16(y0, cg));
            uint8x8_t g1 = vqmovun_s16(vaddq_s16(y1, cg));
            uint8x8_t b0 = vqmovun_s16(vaddq_s16(y0, cb));
            uint8x8_t b1 = vqmovun_s16(vaddq_s16(y1, cb));

            uint8x8x2_t ry_pair = { { q.val[1], q.val[3] } };
            uint8x8x2_t rr_pair = { { r0, r1 } };
            uint8x8x2_t rg_pair = { { g0, g1 } };
            uint8x8x2_t rb_pair = { { b0, b1 } };

            vst2_u8(dy + x, ry_pair);
            vst2_u8(dr + x, rr_pair);
            vst2_u8(dg + x, rg_pair);
            vst2_u8(db + x, rb_pair);
        }
#endif
        for (; x + 2u <= GHOST_SRC_W; x += 2u) {
            gh_i32 u  = (gh_i32)srow[x * 2u + 0u] - 128;
            gh_i32 y0 = (gh_i32)srow[x * 2u + 1u];
            gh_i32 v  = (gh_i32)srow[x * 2u + 2u] - 128;
            gh_i32 y1 = (gh_i32)srow[x * 2u + 3u];

            gh_i32 cr = ghost_rshr_s16_7(202 * v);
            gh_i32 cg = ghost_rshr_s16_7(-(24 * u + 60 * v));
            gh_i32 cb = ghost_rshr_s16_7(238 * u);

            dy[x + 0u] = (gh_u8)y0;
            dy[x + 1u] = (gh_u8)y1;
            dr[x + 0u] = ghost_clamp_u8(y0 + cr);
            dr[x + 1u] = ghost_clamp_u8(y1 + cr);
            dg[x + 0u] = ghost_clamp_u8(y0 + cg);
            dg[x + 1u] = ghost_clamp_u8(y1 + cg);
            db[x + 0u] = ghost_clamp_u8(y0 + cb);
            db[x + 1u] = ghost_clamp_u8(y1 + cb);
        }
    }
}

void ghost_extract_luma_only(
    const gh_u8 *uyvy, gh_u32 src_h, gh_u32 stride,
    gh_u8 *out_y)
{
    if (!uyvy || !out_y || src_h == 0u || src_h > GHOST_SRC_MAX_H) return;
    for (gh_u32 y = 0u; y < src_h; ++y) {
        const gh_u8 *srow = uyvy + y * stride;
        gh_u8 *dy = out_y + y * GHOST_SRC_W;
        gh_u32 x = 0u;
#if GHOST_USE_NEON
        for (; x + 16u <= GHOST_SRC_W; x += 16u) {
            uint8x16x2_t p = vld2q_u8(srow + x * 2u);
            vst1q_u8(dy + x, p.val[1]);
        }
#endif
        for (; x < GHOST_SRC_W; ++x) {
            dy[x] = srow[x * 2u + 1u];
        }
    }
}

/* =========================================================================
 * Stage 2: Pure Integer ARM64 NEON Alpha Blend (30% / 50% Bit-Exact)
 * ========================================================================= */
void ghost_neon_alpha_blend_u8(
    const gh_u8 *ref_buf, const gh_u8 *live_buf, gh_u8 *out_buf,
    gh_u32 count, gh_u32 alpha_q8)
{
    if (!ref_buf || !live_buf || !out_buf || count == 0u) return;
    if (alpha_q8 > 256u) alpha_q8 = 256u;
    gh_u32 inv_q8 = 256u - alpha_q8;

    gh_u32 i = 0u;
#if GHOST_USE_NEON
    if (alpha_q8 < 256u && inv_q8 < 256u) {
        const uint8x8_t va = vdup_n_u8((gh_u8)alpha_q8);
        const uint8x8_t vb = vdup_n_u8((gh_u8)inv_q8);
        for (; i + 16u <= count; i += 16u) {
            uint8x16_t vr = vld1q_u8(ref_buf + i);
            uint8x16_t vl = vld1q_u8(live_buf + i);

            uint16x8_t acc_lo = vmull_u8(vget_low_u8(vr), va);
            uint16x8_t acc_hi = vmull_u8(vget_high_u8(vr), va);
            acc_lo = vmlal_u8(acc_lo, vget_low_u8(vl), vb);
            acc_hi = vmlal_u8(acc_hi, vget_high_u8(vl), vb);

            uint8x8_t o_lo = vrshrn_n_u16(acc_lo, 8);
            uint8x8_t o_hi = vrshrn_n_u16(acc_hi, 8);
            vst1q_u8(out_buf + i, vcombine_u8(o_lo, o_hi));
        }
    }
#endif
    for (; i < count; ++i) {
        gh_u32 v = ((gh_u32)ref_buf[i] * alpha_q8 + (gh_u32)live_buf[i] * inv_q8 + 128u) >> 8u;
        out_buf[i] = (gh_u8)((v > 255u) ? 255u : v);
    }
}

/* =========================================================================
 * Stage 3: Mode 2/3 Onion Skin (30% / 50%) & Mode 4 Split Wipe 50/50
 * ========================================================================= */
static inline gh_u32 ghost_q4_dither(gh_u32 v8, gh_u32 bayer) {
    /* 4x4 Bayer dithered quantization [0..255] -> [0..15] */
    gh_u32 q = (v8 * 15u + bayer * 16u) >> 8u;
    return (q > 15u) ? 15u : q;
}

void ghost_render_onion_240(
    const gh_u8 *ref_r, const gh_u8 *ref_g, const gh_u8 *ref_b,
    gh_u32 ref_h, gh_u32 alpha_pct,
    gh_u16 *out_640x240, gh_u32 out_y0, gh_u32 out_h)
{
    if (!ref_r || !ref_g || !ref_b || !out_640x240 || ref_h == 0u || out_h == 0u || out_y0 + out_h > GHOST_HALF_OUT_H) {
        return;
    }
    /* Clear top/bottom letterbox margins when 16:9 (out_y0 > 0) */
    for (gh_u32 y = 0u; y < out_y0; ++y) {
        gh_u16 *row = out_640x240 + y * GHOST_OUT_W;
        for (gh_u32 x = 0u; x < GHOST_OUT_W; ++x) row[x] = 0u;
    }
    for (gh_u32 y = out_y0 + out_h; y < GHOST_HALF_OUT_H; ++y) {
        gh_u16 *row = out_640x240 + y * GHOST_OUT_W;
        for (gh_u32 x = 0u; x < GHOST_OUT_W; ++x) row[x] = 0u;
    }

    /* Exact RGBA4444 4x4 Bayer alpha dithering (15*16 = 240 levels; bit-exact for 30%/50% AND 20%/35%/50%/65%!) */
    gh_u32 ap       = (alpha_pct <= 100u) ? alpha_pct : 100u;
    gh_u32 a_scaled = (ap * 240u + 50u) / 100u;
    gh_u32 a_lo     = a_scaled >> 4u;
    gh_u32 a_frac   = a_scaled & 15u;
    gh_u32 a_thr    = 16u - a_frac;

    for (gh_u32 vy = 0u; vy < out_h; ++vy) {
        gh_u32 sy = (vy * ref_h) / out_h;
        if (sy >= ref_h) sy = ref_h - 1u;
        const gh_u8 *sr = ref_r + sy * GHOST_SRC_W;
        const gh_u8 *sg = ref_g + sy * GHOST_SRC_W;
        const gh_u8 *sb = ref_b + sy * GHOST_SRC_W;
        gh_u16 *drow = out_640x240 + (out_y0 + vy) * GHOST_OUT_W;
        gh_u32 by4 = (vy & 3u) << 2u;

        for (gh_u32 sx = 0u; sx < GHOST_SRC_W; ++sx) {
            gh_u32 r8 = sr[sx];
            gh_u32 g8 = sg[sx];
            gh_u32 b8 = sb[sx];
            gh_u32 ox0 = sx * 2u;
            gh_u32 ox1 = ox0 + 1u;
            gh_u32 b0  = k_ghost_bayer4x4[by4 | (ox0 & 3u)];
            gh_u32 b1  = k_ghost_bayer4x4[by4 | (ox1 & 3u)];
            gh_u32 a0  = a_lo + ((a_frac != 0u && b0 >= a_thr) ? 1u : 0u);
            gh_u32 a1  = a_lo + ((a_frac != 0u && b1 >= a_thr) ? 1u : 0u);

            drow[ox0] = ghost_pack_rgba4444(
                ghost_q4_dither(r8, b0), ghost_q4_dither(g8, b0), ghost_q4_dither(b8, b0), a0);
            drow[ox1] = ghost_pack_rgba4444(
                ghost_q4_dither(r8, b1), ghost_q4_dither(g8, b1), ghost_q4_dither(b8, b1), a1);
        }
    }
}

void ghost_render_split_wipe_240(
    const gh_u8 *ref_r, const gh_u8 *ref_g, const gh_u8 *ref_b,
    gh_u32 ref_h,
    gh_u16 *out_640x240, gh_u32 out_y0, gh_u32 out_h)
{
    if (!ref_r || !ref_g || !ref_b || !out_640x240 || ref_h == 0u || out_h == 0u || out_y0 + out_h > GHOST_HALF_OUT_H) {
        return;
    }
    for (gh_u32 y = 0u; y < out_y0; ++y) {
        gh_u16 *row = out_640x240 + y * GHOST_OUT_W;
        for (gh_u32 x = 0u; x < GHOST_OUT_W; ++x) row[x] = 0u;
    }
    for (gh_u32 y = out_y0 + out_h; y < GHOST_HALF_OUT_H; ++y) {
        gh_u16 *row = out_640x240 + y * GHOST_OUT_W;
        for (gh_u32 x = 0u; x < GHOST_OUT_W; ++x) row[x] = 0u;
    }

    for (gh_u32 vy = 0u; vy < out_h; ++vy) {
        gh_u32 sy = (vy * ref_h) / out_h;
        if (sy >= ref_h) sy = ref_h - 1u;
        const gh_u8 *sr = ref_r + sy * GHOST_SRC_W;
        const gh_u8 *sg = ref_g + sy * GHOST_SRC_W;
        const gh_u8 *sb = ref_b + sy * GHOST_SRC_W;
        gh_u16 *drow = out_640x240 + (out_y0 + vy) * GHOST_OUT_W;
        gh_u32 by4 = (vy & 3u) << 2u;

        /* Left half x in [0..318]: locked Reference Frame RGB444 at 100% opacity (A=15) */
        for (gh_u32 sx = 0u; sx < 160u; ++sx) {
            gh_u32 r8 = sr[sx];
            gh_u32 g8 = sg[sx];
            gh_u32 b8 = sb[sx];
            gh_u32 ox0 = sx * 2u;
            gh_u32 ox1 = ox0 + 1u;
            gh_u32 b0  = k_ghost_bayer4x4[by4 | (ox0 & 3u)];
            gh_u32 b1  = k_ghost_bayer4x4[by4 | (ox1 & 3u)];
            drow[ox0] = ghost_pack_rgba4444(
                ghost_q4_dither(r8, b0), ghost_q4_dither(g8, b0), ghost_q4_dither(b8, b0), 15u);
            if (ox1 < 319u) {
                drow[ox1] = ghost_pack_rgba4444(
                    ghost_q4_dither(r8, b1), ghost_q4_dither(g8, b1), ghost_q4_dither(b8, b1), 15u);
            }
        }
        /* Crisp 2 px warm gold center hairline divider (0xFFCA RGBA4444) */
        drow[319] = GHOST_DIVIDER_RGBA4444;
        drow[320] = GHOST_DIVIDER_RGBA4444;

        /* Right half x in [321..639]: 100% transparent live camera feed */
        for (gh_u32 x = 321u; x < GHOST_OUT_W; ++x) {
            drow[x] = 0u;
        }
    }
}

/* =========================================================================
 * Stage 4: Mode 5 Real-Time ARM64 NEON Edge-Diff Alignment (`uabd`!)
 * ========================================================================= */
void ghost_render_edge_diff_240(
    const gh_u8 *live_y, const gh_u8 *ref_y,
    gh_u32 src_h,
    gh_u16 *out_640x240, gh_u32 out_y0, gh_u32 out_h,
    ghost_edge_stats_t *out_stats)
{
    if (!live_y || !ref_y || !out_640x240 || src_h == 0u || out_h == 0u || out_y0 + out_h > GHOST_HALF_OUT_H) {
        return;
    }
    for (gh_u32 y = 0u; y < out_y0; ++y) {
        gh_u16 *row = out_640x240 + y * GHOST_OUT_W;
        for (gh_u32 x = 0u; x < GHOST_OUT_W; ++x) row[x] = 0u;
    }
    for (gh_u32 y = out_y0 + out_h; y < GHOST_HALF_OUT_H; ++y) {
        gh_u16 *row = out_640x240 + y * GHOST_OUT_W;
        for (gh_u32 x = 0u; x < GHOST_OUT_W; ++x) row[x] = 0u;
    }

    gh_u32 total_sad = 0u;
    gh_u32 divergent_px = 0u;
    gh_u32 total_px = out_h * GHOST_SRC_W;

    for (gh_u32 vy = 0u; vy < out_h; ++vy) {
        gh_u32 sy = (vy * src_h) / out_h;
        if (sy >= src_h) sy = src_h - 1u;
        const gh_u8 *ly = live_y + sy * GHOST_SRC_W;
        const gh_u8 *ry = ref_y  + sy * GHOST_SRC_W;
        gh_u16 *drow = out_640x240 + (out_y0 + vy) * GHOST_OUT_W;

        gh_u32 sx = 0u;
#if GHOST_USE_NEON
        const uint8x16_t v_dead = vdupq_n_u8(GHOST_EDGE_DEADZONE);
        const uint8x16_t v_zero8 = vdupq_n_u8(0u);
        const uint8x16_t v_one8  = vdupq_n_u8(1u);
        const uint16x8_t v_a15   = vdupq_n_u16(0x000Fu);
        uint32x4_t v_row_sad = vdupq_n_u32(0u);
        uint32x4_t v_row_div = vdupq_n_u32(0u);

        for (; sx + 16u <= GHOST_SRC_W; sx += 16u) {
            uint8x16_t vl = vld1q_u8(ly + sx);
            uint8x16_t vr = vld1q_u8(ry + sx);

            /* Real ARM64 NEON `uabd` (|Live - Ref|) + deadzone clamp (`uqsub`) */
            uint8x16_t vdiff = vabdq_u8(vl, vr);
            uint8x16_t vmag  = vqsubq_u8(vdiff, v_dead);

            /* Accumulate exact SAD via `uaddw` / `uaddlp` / `addv` */
            uint16x8_t s16 = vaddw_u8(vmovl_u8(vget_low_u8(vdiff)), vget_high_u8(vdiff));
            v_row_sad = vpadalq_u16(v_row_sad, s16);

            /* Count divergent pixels (vmag > 0) */
            uint8x16_t is_div = vcgtq_u8(vmag, v_zero8);
            uint8x16_t d_cnt  = vandq_u8(is_div, v_one8);
            uint16x8_t d16    = vaddw_u8(vmovl_u8(vget_low_u8(d_cnt)), vget_high_u8(d_cnt));
            v_row_div = vpadalq_u16(v_row_div, d16);

            /* Amplify edge error 2x saturating (`uqadd`) -> 4-bit intensity [0..15] */
            uint8x16_t vboost = vqaddq_u8(vmag, vmag);
            uint8x16_t vmag4  = vshrq_n_u8(vboost, 4);

            /* Directional hue: Live > Ref -> warm amber (R=m, G=(m*10)>>4, B=(m*2)>>4)
             *                  Ref > Live -> electric cyan (R=(m*2)>>4, G=(m*13)>>4, B=m) */
            uint8x16_t live_gt = vcgtq_u8(vl, vr);

            /* Amber channels */
            uint16x8_t am_g_lo = vmull_u8(vget_low_u8(vmag4),  vdup_n_u8(10u));
            uint16x8_t am_g_hi = vmull_u8(vget_high_u8(vmag4), vdup_n_u8(10u));
            uint8x16_t am_g    = vcombine_u8(vshrn_n_u16(am_g_lo, 4), vshrn_n_u16(am_g_hi, 4));
            uint8x16_t am_b    = vshrq_n_u8(vmag4, 3);

            /* Cyan channels */
            uint16x8_t cy_g_lo = vmull_u8(vget_low_u8(vmag4),  vdup_n_u8(13u));
            uint16x8_t cy_g_hi = vmull_u8(vget_high_u8(vmag4), vdup_n_u8(13u));
            uint8x16_t cy_g    = vcombine_u8(vshrn_n_u16(cy_g_lo, 4), vshrn_n_u16(cy_g_hi, 4));
            uint8x16_t cy_r    = vshrq_n_u8(vmag4, 3);

            uint8x16_t r4 = vbslq_u8(live_gt, vmag4, cy_r);
            uint8x16_t g4 = vbslq_u8(live_gt, am_g,  cy_g);
            uint8x16_t b4 = vbslq_u8(live_gt, am_b,  vmag4);

            /* Mask out exact-aligned pixels (vmag == 0 -> R=0, G=0, B=0, A=15 -> pure black 0x000F!) */
            r4 = vandq_u8(r4, is_div);
            g4 = vandq_u8(g4, is_div);
            b4 = vandq_u8(b4, is_div);

            /* Pack 16 RGBA4444 pixels & horizontal 2x duplicate into 32 output pixels (64 B) */
            uint16x8_t p_lo = vorrq_u16(vorrq_u16(vshlq_n_u16(vmovl_u8(vget_low_u8(r4)), 12),
                                                  vshlq_n_u16(vmovl_u8(vget_low_u8(g4)), 8)),
                                        vorrq_u16(vshlq_n_u16(vmovl_u8(vget_low_u8(b4)), 4), v_a15));
            uint16x8_t p_hi = vorrq_u16(vorrq_u16(vshlq_n_u16(vmovl_u8(vget_high_u8(r4)), 12),
                                                  vshlq_n_u16(vmovl_u8(vget_high_u8(g4)), 8)),
                                        vorrq_u16(vshlq_n_u16(vmovl_u8(vget_high_u8(b4)), 4), v_a15));

            uint16x8x2_t d_lo = { { p_lo, p_lo } };
            uint16x8x2_t d_hi = { { p_hi, p_hi } };
            vst2q_u16(drow + sx * 2u,       d_lo);
            vst2q_u16(drow + sx * 2u + 16u, d_hi);
        }
        total_sad    += vaddvq_u32(v_row_sad);
        divergent_px += vaddvq_u32(v_row_div);
#endif
        for (; sx < GHOST_SRC_W; ++sx) {
            gh_u32 l = ly[sx];
            gh_u32 r = ry[sx];
            gh_u32 diff = (l >= r) ? (l - r) : (r - l);
            total_sad += diff;

            gh_u16 px = GHOST_BLACK_RGBA4444;
            if (diff > GHOST_EDGE_DEADZONE) {
                divergent_px++;
                gh_u32 mag = diff - GHOST_EDGE_DEADZONE;
                gh_u32 boost = mag + mag;
                if (boost > 255u) boost = 255u;
                gh_u32 m4 = boost >> 4u;
                if (l > r) {
                    /* Warm amber */
                    px = ghost_pack_rgba4444(m4, (m4 * 10u) >> 4u, m4 >> 3u, 15u);
                } else {
                    /* Electric cyan */
                    px = ghost_pack_rgba4444(m4 >> 3u, (m4 * 13u) >> 4u, m4, 15u);
                }
            }
            drow[sx * 2u + 0u] = px;
            drow[sx * 2u + 1u] = px;
        }
    }

    if (out_stats) {
        out_stats->total_sad     = total_sad;
        out_stats->divergent_px  = divergent_px;
        out_stats->total_px      = total_px;
        out_stats->mean_diff_x10 = total_px ? ((total_sad * 10u + (total_px >> 1u)) / total_px) : 0u;
    }
}

/* =========================================================================
 * Stage 5: Mode 6 Real-Time Center 16x16 ARM64 NEON Spot IRE + Stop Meter
 * ========================================================================= */
void ghost_measure_spot_16x16(
    const gh_u8 *live_uyvy, gh_u32 src_h, gh_u32 stride,
    ghost_spot_meter_t *out_spot)
{
    if (!live_uyvy || !out_spot || src_h < GHOST_SPOT_BOX || stride < GHOST_SRC_W * 2u) {
        return;
    }
    gh_u32 x0 = (GHOST_SRC_W - GHOST_SPOT_BOX) / 2u; /* 152 (even, 304 B = 16B aligned) */
    gh_u32 y0 = (src_h - GHOST_SPOT_BOX) / 2u;

    gh_u32 sum_y = 0u, sum_r = 0u, sum_g = 0u, sum_b = 0u;
    gh_u32 peak_y = 0u, peak_rgb = 0u;

#if GHOST_USE_NEON
    const int16x8_t v_128 = vdupq_n_s16(128);
    uint32x4_t v_sum_y = vdupq_n_u32(0u);
    uint32x4_t v_sum_r = vdupq_n_u32(0u);
    uint32x4_t v_sum_g = vdupq_n_u32(0u);
    uint32x4_t v_sum_b = vdupq_n_u32(0u);
    uint8x8_t  v_max_y = vdup_n_u8(0u);
    uint8x8_t  v_max_c = vdup_n_u8(0u);

    for (gh_u32 dy = 0u; dy < GHOST_SPOT_BOX; ++dy) {
        const gh_u8 *srow = live_uyvy + (y0 + dy) * stride + x0 * 2u;
        uint8x8x4_t q = vld4_u8(srow); /* 16 pixels = 8 UYVY pairs in ONE NEON load! */
        int16x8_t du = vsubq_s16(vreinterpretq_s16_u16(vmovl_u8(q.val[0])), v_128);
        int16x8_t dv = vsubq_s16(vreinterpretq_s16_u16(vmovl_u8(q.val[2])), v_128);

        int16x8_t cr = vrshrq_n_s16(vmulq_n_s16(dv, 202), 7);
        int16x8_t cg = vrshrq_n_s16(vsubq_s16(vdupq_n_s16(0),
                                              vaddq_s16(vmulq_n_s16(du, 24), vmulq_n_s16(dv, 60))), 7);
        int16x8_t cb = vrshrq_n_s16(vmulq_n_s16(du, 238), 7);

        int16x8_t y0v = vreinterpretq_s16_u16(vmovl_u8(q.val[1]));
        int16x8_t y1v = vreinterpretq_s16_u16(vmovl_u8(q.val[3]));

        uint8x8_t r0 = vqmovun_s16(vaddq_s16(y0v, cr));
        uint8x8_t r1 = vqmovun_s16(vaddq_s16(y1v, cr));
        uint8x8_t g0 = vqmovun_s16(vaddq_s16(y0v, cg));
        uint8x8_t g1 = vqmovun_s16(vaddq_s16(y1v, cg));
        uint8x8_t b0 = vqmovun_s16(vaddq_s16(y0v, cb));
        uint8x8_t b1 = vqmovun_s16(vaddq_s16(y1v, cb));

        v_sum_y = vpadalq_u16(v_sum_y, vaddw_u8(vmovl_u8(q.val[1]), q.val[3]));
        v_sum_r = vpadalq_u16(v_sum_r, vaddw_u8(vmovl_u8(r0), r1));
        v_sum_g = vpadalq_u16(v_sum_g, vaddw_u8(vmovl_u8(g0), g1));
        v_sum_b = vpadalq_u16(v_sum_b, vaddw_u8(vmovl_u8(b0), b1));

        v_max_y = vmax_u8(v_max_y, vmax_u8(q.val[1], q.val[3]));
        uint8x8_t mc0 = vmax_u8(vmax_u8(r0, g0), b0);
        uint8x8_t mc1 = vmax_u8(vmax_u8(r1, g1), b1);
        v_max_c = vmax_u8(v_max_c, vmax_u8(mc0, mc1));
    }
    sum_y    = vaddvq_u32(v_sum_y);
    sum_r    = vaddvq_u32(v_sum_r);
    sum_g    = vaddvq_u32(v_sum_g);
    sum_b    = vaddvq_u32(v_sum_b);
    peak_y   = vmaxv_u8(v_max_y);
    peak_rgb = vmaxv_u8(v_max_c);
#else
    for (gh_u32 dy = 0u; dy < GHOST_SPOT_BOX; ++dy) {
        const gh_u8 *srow = live_uyvy + (y0 + dy) * stride + x0 * 2u;
        for (gh_u32 dx = 0u; dx < GHOST_SPOT_BOX; dx += 2u) {
            gh_i32 u  = (gh_i32)srow[dx * 2u + 0u] - 128;
            gh_i32 y0i = (gh_i32)srow[dx * 2u + 1u];
            gh_i32 v  = (gh_i32)srow[dx * 2u + 2u] - 128;
            gh_i32 y1i = (gh_i32)srow[dx * 2u + 3u];

            gh_i32 cr = ghost_rshr_s16_7(202 * v);
            gh_i32 cg = ghost_rshr_s16_7(-(24 * u + 60 * v));
            gh_i32 cb = ghost_rshr_s16_7(238 * u);

            gh_u8 r0 = ghost_clamp_u8(y0i + cr), r1 = ghost_clamp_u8(y1i + cr);
            gh_u8 g0 = ghost_clamp_u8(y0i + cg), g1 = ghost_clamp_u8(y1i + cg);
            gh_u8 b0 = ghost_clamp_u8(y0i + cb), b1 = ghost_clamp_u8(y1i + cb);

            sum_y += (gh_u32)y0i + (gh_u32)y1i;
            sum_r += (gh_u32)r0  + (gh_u32)r1;
            sum_g += (gh_u32)g0  + (gh_u32)g1;
            sum_b += (gh_u32)b0  + (gh_u32)b1;

            if ((gh_u32)y0i > peak_y) peak_y = (gh_u32)y0i;
            if ((gh_u32)y1i > peak_y) peak_y = (gh_u32)y1i;
            gh_u32 c0 = r0; if (g0 > c0) c0 = g0; if (b0 > c0) c0 = b0;
            gh_u32 c1 = r1; if (g1 > c1) c1 = g1; if (b1 > c1) c1 = b1;
            if (c0 > peak_rgb) peak_rgb = c0;
            if (c1 > peak_rgb) peak_rgb = c1;
        }
    }
#endif

    gh_u32 mean_y   = (sum_y + 128u) >> 8u;
    gh_u32 mean_r   = (sum_r + 128u) >> 8u;
    gh_u32 mean_g   = (sum_g + 128u) >> 8u;
    gh_u32 mean_b   = (sum_b + 128u) >> 8u;
    gh_u32 ire      = ghost_y8_to_ire(mean_y);
    gh_u32 peak_ire = ghost_y8_to_ire(peak_y);
    gh_i32 stop_x10 = ghost_slog3_ire_to_stop_x10(ire);
    gh_u32 clip     = (ire >= GHOST_SLOG3_CLIP_IRE || peak_ire >= GHOST_SLOG3_CLIP_IRE ||
                       peak_rgb >= GHOST_SLOG3_CLIP_RGB) ? 1u : 0u;

    out_spot->valid    = 1u;
    out_spot->mean_y   = mean_y;
    out_spot->mean_r   = mean_r;
    out_spot->mean_g   = mean_g;
    out_spot->mean_b   = mean_b;
    out_spot->peak_y   = peak_y;
    out_spot->peak_rgb = peak_rgb;
    out_spot->ire      = ire;
    out_spot->peak_ire = peak_ire;
    out_spot->stop_x10 = stop_x10;
    out_spot->clip     = clip;
    out_spot->seq      = out_spot->seq + 1u;
    ghost_format_spot_pill_text(ire, stop_x10, clip, out_spot->pill_text);
}

/* =========================================================================
 * Stage 6: Porter-Duff UNDER (`dst_hud OVER src_fx`) OffBitmap Compositor
 * ========================================================================= */
gh_u16 ghost_composite_under_hud_rgba4444(gh_u16 dst_hud, gh_u16 src_fx) {
    gh_u32 sa = (gh_u32)(src_fx & 0xFu);
    if (sa == 0u) return dst_hud;
    gh_u32 da = (gh_u32)(dst_hud & 0xFu);
    if (da == 0u) return src_fx;
    if (da == 0xFu) return dst_hud;

    gh_u32 inv_da = 15u - da;
    gh_u32 w_dst  = da * 15u;
    gh_u32 w_src  = sa * inv_da;
    gh_u32 denom  = w_dst + w_src;
    gh_u32 out_a  = (denom + 7u) / 15u;
    if (out_a > 15u) out_a = 15u;
    if (out_a == 0u) return 0u;
    gh_u32 half = denom >> 1u;

    gh_u32 dr = (gh_u32)((dst_hud >> 12u) & 0xFu);
    gh_u32 dg = (gh_u32)((dst_hud >>  8u) & 0xFu);
    gh_u32 db = (gh_u32)((dst_hud >>  4u) & 0xFu);
    gh_u32 sr = (gh_u32)((src_fx  >> 12u) & 0xFu);
    gh_u32 sg = (gh_u32)((src_fx  >>  8u) & 0xFu);
    gh_u32 sb = (gh_u32)((src_fx  >>  4u) & 0xFu);

    gh_u32 or4 = (dr * w_dst + sr * w_src + half) / denom;
    gh_u32 og4 = (dg * w_dst + sg * w_src + half) / denom;
    gh_u32 ob4 = (db * w_dst + sb * w_src + half) / denom;
    if (or4 > 15u) or4 = 15u;
    if (og4 > 15u) og4 = 15u;
    if (ob4 > 15u) ob4 = 15u;
    return ghost_pack_rgba4444(or4, og4, ob4, out_a);
}

gh_u32 ghost_composite_under_hud_abgr8888_from_rgba4444(gh_u32 dst_hud, gh_u16 src_fx) {
    gh_u32 sa4 = (gh_u32)(src_fx & 0xFu);
    if (sa4 == 0u) return dst_hud;
    gh_u32 sr = ((gh_u32)(src_fx >> 12u) & 0xFu) * 17u;
    gh_u32 sg = ((gh_u32)(src_fx >>  8u) & 0xFu) * 17u;
    gh_u32 sb = ((gh_u32)(src_fx >>  4u) & 0xFu) * 17u;
    gh_u32 sa = sa4 * 17u;

    gh_u32 da = (dst_hud >> 24u) & 0xFFu;
    if (da == 0u) return (sa << 24u) | (sb << 16u) | (sg << 8u) | sr;
    if (da == 0xFFu) return dst_hud;

    gh_u32 inv_da = 255u - da;
    gh_u32 w_dst  = da * 255u;
    gh_u32 w_src  = sa * inv_da;
    gh_u32 denom  = w_dst + w_src;
    gh_u32 half   = denom >> 1u;

    gh_u32 dr = (dst_hud >>  0u) & 0xFFu;
    gh_u32 dg = (dst_hud >>  8u) & 0xFFu;
    gh_u32 db = (dst_hud >> 16u) & 0xFFu;

    gh_u32 or8 = (dr * w_dst + sr * w_src + half) / denom;
    gh_u32 og8 = (dg * w_dst + sg * w_src + half) / denom;
    gh_u32 ob8 = (db * w_dst + sb * w_src + half) / denom;
    gh_u32 oa8 = (denom + 127u) / 255u;
    if (or8 > 255u) or8 = 255u;
    if (og8 > 255u) og8 = 255u;
    if (ob8 > 255u) ob8 = 255u;
    if (oa8 > 255u) oa8 = 255u;
    return (oa8 << 24u) | (ob8 << 16u) | (og8 << 8u) | or8;
}

void ghost_composite_row_under_hud_n(gh_u16 *dst_row, const gh_u16 *src_row, gh_u32 width) {
    gh_u32 x = 0u;
#if GHOST_USE_NEON
    const uint16x8_t v_mask_a = vdupq_n_u16(0x000Fu);
    const uint16x8_t v_zero   = vdupq_n_u16(0x0000u);
    const uint16x8_t v_opaque = vdupq_n_u16(0x000Fu);

    for (; x + 8u <= width; x += 8u) {
        uint16x8_t v_src = vld1q_u16(src_row + x);
        uint16x8_t v_sa  = vandq_u16(v_src, v_mask_a);
        if (vmaxvq_u16(v_sa) == 0u) continue;

        uint16x8_t v_dst = vld1q_u16(dst_row + x);
        uint16x8_t v_da  = vandq_u16(v_dst, v_mask_a);

        uint16x8_t is_da_zero   = vceqq_u16(v_da, v_zero);
        uint16x8_t is_da_opaque = vceqq_u16(v_da, v_opaque);
        uint16x8_t is_sa_zero   = vceqq_u16(v_sa, v_zero);
        uint16x8_t is_fast      = vorrq_u16(vorrq_u16(is_da_zero, is_da_opaque), is_sa_zero);

        if (vminvq_u16(is_fast) == 0xFFFFu) {
            uint16x8_t take_src = vbicq_u16(is_da_zero, is_sa_zero);
            vst1q_u16(dst_row + x, vbslq_u16(take_src, v_src, v_dst));
        } else {
            for (gh_u32 k = 0u; k < 8u; ++k) {
                dst_row[x + k] = ghost_composite_under_hud_rgba4444(dst_row[x + k], src_row[x + k]);
            }
        }
    }
#endif
    for (; x < width; ++x) {
        dst_row[x] = ghost_composite_under_hud_rgba4444(dst_row[x], src_row[x]);
    }
}

void ghost_blit_240_to_offbmp_under_hud(
    void *dst_virt, gh_u32 bmp_w, gh_u32 bmp_h, gh_u32 rowpx, gh_u32 fmt,
    const gh_u16 *src_640x240, gh_u32 active_y0_240, gh_u32 active_h_240)
{
    if (!dst_virt || !src_640x240 || bmp_w == 0u || bmp_h == 0u || rowpx < bmp_w || active_h_240 == 0u) {
        return;
    }
    if (active_y0_240 >= GHOST_HALF_OUT_H) return;
    if (active_y0_240 + active_h_240 > GHOST_HALF_OUT_H) {
        active_h_240 = GHOST_HALF_OUT_H - active_y0_240;
    }

    if (fmt == 1u) {
        gh_u16 *dst16 = (gh_u16 *)dst_virt;
        if (bmp_w == GHOST_OUT_W && bmp_h == GHOST_OUT_H) {
            for (gh_u32 sy = active_y0_240; sy < active_y0_240 + active_h_240; ++sy) {
                const gh_u16 *srow = src_640x240 + sy * GHOST_OUT_W;
                gh_u32 dy = sy * 2u;
                ghost_composite_row_under_hud_n(dst16 + (dy + 0u) * rowpx, srow, GHOST_OUT_W);
                ghost_composite_row_under_hud_n(dst16 + (dy + 1u) * rowpx, srow, GHOST_OUT_W);
            }
            return;
        }
        gh_u32 dy0 = (active_y0_240 * bmp_h) / GHOST_HALF_OUT_H;
        gh_u32 dy1 = ((active_y0_240 + active_h_240) * bmp_h) / GHOST_HALF_OUT_H;
        if (dy1 > bmp_h) dy1 = bmp_h;
        for (gh_u32 dy = dy0; dy < dy1; ++dy) {
            gh_u32 sy = (dy * GHOST_HALF_OUT_H) / bmp_h;
            if (sy >= GHOST_HALF_OUT_H) sy = GHOST_HALF_OUT_H - 1u;
            const gh_u16 *srow = src_640x240 + sy * GHOST_OUT_W;
            gh_u16 *drow = dst16 + dy * rowpx;
            for (gh_u32 dx = 0u; dx < bmp_w; ++dx) {
                gh_u32 sx = (dx * GHOST_OUT_W) / bmp_w;
                gh_u16 sp = srow[sx];
                if ((sp & 0xFu) != 0u) {
                    drow[dx] = ghost_composite_under_hud_rgba4444(drow[dx], sp);
                }
            }
        }
    } else if (fmt == 2u) {
        gh_u32 *dst32 = (gh_u32 *)dst_virt;
        gh_u32 dy0 = (active_y0_240 * bmp_h) / GHOST_HALF_OUT_H;
        gh_u32 dy1 = ((active_y0_240 + active_h_240) * bmp_h) / GHOST_HALF_OUT_H;
        if (dy1 > bmp_h) dy1 = bmp_h;
        for (gh_u32 dy = dy0; dy < dy1; ++dy) {
            gh_u32 sy = (dy * GHOST_HALF_OUT_H) / bmp_h;
            if (sy >= GHOST_HALF_OUT_H) sy = GHOST_HALF_OUT_H - 1u;
            const gh_u16 *srow = src_640x240 + sy * GHOST_OUT_W;
            gh_u32 *drow = dst32 + dy * rowpx;
            for (gh_u32 dx = 0u; dx < bmp_w; ++dx) {
                gh_u32 sx = (bmp_w == GHOST_OUT_W) ? dx : ((dx * GHOST_OUT_W) / bmp_w);
                gh_u16 sp = srow[sx];
                if ((sp & 0xFu) != 0u) {
                    drow[dx] = ghost_composite_under_hud_abgr8888_from_rgba4444(drow[dx], sp);
                }
            }
        }
    }
}

/* =========================================================================
 * Stage 7: Native 640x480 Center Reticle + Bottom-Center Spot IRE HUD Pill
 * ========================================================================= */
static inline void ghost_put_px_under(
    void *dst_virt, gh_u32 bmp_w, gh_u32 bmp_h, gh_u32 rowpx, gh_u32 fmt,
    gh_u32 x, gh_u32 y, gh_u16 px16)
{
    if (x >= bmp_w || y >= bmp_h) return;
    if (fmt == 1u) {
        gh_u16 *p = (gh_u16 *)dst_virt + y * rowpx + x;
        *p = ghost_composite_under_hud_rgba4444(*p, px16);
    } else if (fmt == 2u) {
        gh_u32 *p = (gh_u32 *)dst_virt + y * rowpx + x;
        *p = ghost_composite_under_hud_abgr8888_from_rgba4444(*p, px16);
    }
}

void ghost_draw_spot_hud_offbmp(
    void *dst_virt, gh_u32 bmp_w, gh_u32 bmp_h, gh_u32 rowpx, gh_u32 fmt,
    const ghost_spot_meter_t *spot)
{
    if (!dst_virt || !spot || !spot->valid || bmp_w < 320u || bmp_h < 240u || rowpx < bmp_w) {
        return;
    }

    /* Accent color: crimson on CLIP!, Leica teal on middle grey (|stop| <= 0.5 EV), warm gold otherwise */
    gh_u16 accent16 = spot->clip ? 0xF35Fu
                    : ((spot->stop_x10 >= -5 && spot->stop_x10 <= 5) ? 0x1CCFu : 0xFA2Fu);
    gh_u16 text16   = spot->clip ? 0xFFDFu : 0xFFFFu;
    gh_u16 glass16  = 0x111Cu; /* Dark Leica translucent glass (A=12/15) */
    gh_u16 shadow16 = 0x000Bu; /* Crisp dark reticle drop shadow */

    /* 1. Center 32x32 corner-bracket spot reticle matching the exact 16x16 PRC L1 spot box */
    gh_u32 cx = bmp_w / 2u;
    gh_u32 cy = bmp_h / 2u;
    gh_u32 rx0 = cx - 16u, rx1 = cx + 15u;
    gh_u32 ry0 = cy - 16u, ry1 = cy + 15u;
    const gh_u32 arm = 7u;

    for (gh_u32 k = 0u; k < arm; ++k) {
        /* Top-left & Top-right brackets (with 1 px outer dark shadow) */
        ghost_put_px_under(dst_virt, bmp_w, bmp_h, rowpx, fmt, rx0 + k, ry0 - 1u, shadow16);
        ghost_put_px_under(dst_virt, bmp_w, bmp_h, rowpx, fmt, rx0 + k, ry0,      accent16);
        ghost_put_px_under(dst_virt, bmp_w, bmp_h, rowpx, fmt, rx0 - 1u, ry0 + k, shadow16);
        ghost_put_px_under(dst_virt, bmp_w, bmp_h, rowpx, fmt, rx0,      ry0 + k, accent16);

        ghost_put_px_under(dst_virt, bmp_w, bmp_h, rowpx, fmt, rx1 - k, ry0 - 1u, shadow16);
        ghost_put_px_under(dst_virt, bmp_w, bmp_h, rowpx, fmt, rx1 - k, ry0,      accent16);
        ghost_put_px_under(dst_virt, bmp_w, bmp_h, rowpx, fmt, rx1 + 1u, ry0 + k, shadow16);
        ghost_put_px_under(dst_virt, bmp_w, bmp_h, rowpx, fmt, rx1,      ry0 + k, accent16);

        /* Bottom-left & Bottom-right brackets */
        ghost_put_px_under(dst_virt, bmp_w, bmp_h, rowpx, fmt, rx0 + k, ry1 + 1u, shadow16);
        ghost_put_px_under(dst_virt, bmp_w, bmp_h, rowpx, fmt, rx0 + k, ry1,      accent16);
        ghost_put_px_under(dst_virt, bmp_w, bmp_h, rowpx, fmt, rx0 - 1u, ry1 - k, shadow16);
        ghost_put_px_under(dst_virt, bmp_w, bmp_h, rowpx, fmt, rx0,      ry1 - k, accent16);

        ghost_put_px_under(dst_virt, bmp_w, bmp_h, rowpx, fmt, rx1 - k, ry1 + 1u, shadow16);
        ghost_put_px_under(dst_virt, bmp_w, bmp_h, rowpx, fmt, rx1 - k, ry1,      accent16);
        ghost_put_px_under(dst_virt, bmp_w, bmp_h, rowpx, fmt, rx1 + 1u, ry1 - k, shadow16);
        ghost_put_px_under(dst_virt, bmp_w, bmp_h, rowpx, fmt, rx1,      ry1 - k, accent16);
    }
    /* Tiny 1 px center crosshair dot */
    ghost_put_px_under(dst_virt, bmp_w, bmp_h, rowpx, fmt, cx, cy, accent16);

    /* 2. Crisp non-overlapping bottom-center HUD pill (y = 396..417 on 640x480, above Sony bottom bar) */
    gh_u32 nglyphs = 0u, pos = 0u;
    while (nglyphs < 34u && ghost_next_glyph(spot->pill_text, &pos) != 0xFFFFFFFFu) {
        nglyphs++;
    }
    if (nglyphs == 0u) return;

    gh_u32 text_w = nglyphs * 6u - 1u;
    gh_u32 pad_x  = 12u;
    gh_u32 pill_w = text_w + 2u * pad_x;
    gh_u32 pill_h = 22u;
    if (pill_w > bmp_w - 16u) pill_w = bmp_w - 16u;
    gh_u32 px0 = (bmp_w - pill_w) / 2u;
    gh_u32 py0 = (bmp_h >= 460u) ? (bmp_h - 84u) : (bmp_h - 32u); /* y=396 on 640x480 */

    gh_u32 gx0 = px0 + pad_x;
    gh_u32 gy0 = py0 + (pill_h - 7u) / 2u;

    /* Pre-decode glyph indices once (<= 34 chars) so background & bright text composite
     * in a single pass strictly UNDER Sony HUD (never burying text behind our own glass!). */
    gh_u8 g_idx[34];
    pos = 0u;
    for (gh_u32 gi = 0u; gi < nglyphs; ++gi) {
        gh_u32 idx = ghost_next_glyph(spot->pill_text, &pos);
        g_idx[gi] = (idx < 46u) ? (gh_u8)idx : 0u;
    }

    for (gh_u32 dy = 0u; dy < pill_h; ++dy) {
        gh_u32 y = py0 + dy;
        for (gh_u32 dx = 0u; dx < pill_w; ++dx) {
            /* Subtle 1 px chamfered corners */
            if ((dy == 0u || dy == pill_h - 1u) && (dx == 0u || dx == pill_w - 1u)) {
                continue;
            }
            gh_u32 x = px0 + dx;
            int is_border = (dy == 0u || dy == pill_h - 1u || dx == 0u || dx == pill_w - 1u);
            gh_u16 col = is_border ? accent16 : glass16;
            /* Left 3 px accent bar inside pill */
            if (!is_border && dx <= 3u) {
                col = accent16;
            } else if (!is_border && y >= gy0 && y < gy0 + 7u && x >= gx0) {
                gh_u32 rx = x - gx0;
                gh_u32 gi = rx / 6u;
                gh_u32 gc = rx % 6u;
                if (gi < nglyphs && gc < 5u) {
                    if ((k_ghost_font5x7[g_idx[gi]][y - gy0] & (0x10u >> gc)) != 0u) {
                        col = text16;
                    }
                }
            }
            ghost_put_px_under(dst_virt, bmp_w, bmp_h, rowpx, fmt, x, y, col);
        }
    }
}

/* =========================================================================
 * Stage 8: Freestanding PPM ("P6\n<W> <H>\n255\n") Header Formatter
 * ========================================================================= */
static gh_u32 ghost_append_u32(char *dst, gh_u32 pos, gh_u32 val) {
    char rev[12];
    gh_u32 n = 0u;
    if (val == 0u) {
        dst[pos++] = '0';
        return pos;
    }
    while (val > 0u && n < 10u) {
        rev[n++] = (char)('0' + (val % 10u));
        val /= 10u;
    }
    while (n > 0u) {
        dst[pos++] = rev[--n];
    }
    return pos;
}

gh_u32 ghost_format_ppm_header(gh_u32 w, gh_u32 h, char out_hdr[32]) {
    if (!out_hdr) return 0u;
    gh_u32 p = 0u;
    out_hdr[p++] = 'P'; out_hdr[p++] = '6'; out_hdr[p++] = '\n';
    p = ghost_append_u32(out_hdr, p, w);
    out_hdr[p++] = ' ';
    p = ghost_append_u32(out_hdr, p, h);
    out_hdr[p++] = '\n';
    out_hdr[p++] = '2'; out_hdr[p++] = '5'; out_hdr[p++] = '5'; out_hdr[p++] = '\n';
    out_hdr[p] = '\0';
    return p;
}
