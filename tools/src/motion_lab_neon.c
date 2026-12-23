/*
 * motion_lab_neon.c — Pure-Integer ARM64 NEON Smooth Reflection Stacker,
 *                     Freestanding Baseline JPEG Codec, Holy-Grail Exposure-Ramping SM,
 *                     and Focus-Bracketed Hypertimelapse SM (`motion_lab_c2_v1`).
 *
 * Invariants:
 *   - 0 floating-point types or instructions (100% pure integer + integer NEON SIMD)
 *   - 0 libc calls / 0 malloc / 0 heap (caller passes anonymous mmap scratch, unmapped on finish)
 *   - Bit-exact parity between ARM64 NEON and ML_FORCE_SCALAR reference across all N in {8, 16, 32}
 *   - Zero overflow: 32 frames * 255 = 8,160 << 65,535 (u16 accumulator)
 */
#include "motion_lab_core.h"

#if defined(__aarch64__) && !defined(ML_FORCE_SCALAR)
#include <arm_neon.h>
#define ML_USE_NEON 1
#else
#define ML_USE_NEON 0
#endif

static inline __attribute__((unused)) void ml_zero(void *dst, u32 n) {
    u8 *p = (u8 *)dst;
    while (n--) *p++ = 0u;
}

static inline __attribute__((unused)) void ml_copy(void *dst, const void *src, u32 n) {
    u8 *d = (u8 *)dst;
    const u8 *s = (const u8 *)src;
    while (n--) *d++ = *s++;
}

static inline __attribute__((unused)) u8 ml_clamp_u8(i32 v) {
    if (v < 0) return 0u;
    if (v > 255) return 255u;
    return (u8)v;
}

/* =========================================================================
 * 1. ARM64 NEON Pure-Integer N-Frame Averaging & Luma Telemetry Kernels
 * ========================================================================= */

/* Accumulate u8 pixel plane into u16 sum buffer: acc[i] += src[i].
 * Max for N=32 frames is 32*255 = 8160 (zero u16 overflow!). */
void ml_neon_accum_u8_to_u16(u16 *acc, const u8 *src, u32 n) {
    u32 i = 0u;
#if ML_USE_NEON
    for (; i + 16u <= n; i += 16u) {
        uint8x16_t s  = vld1q_u8(src + i);
        uint16x8_t a0 = vld1q_u16(acc + i);
        uint16x8_t a1 = vld1q_u16(acc + i + 8u);
        a0 = vaddw_u8(a0, vget_low_u8(s));
        a1 = vaddw_high_u8(a1, s);
        vst1q_u16(acc + i, a0);
        vst1q_u16(acc + i + 8u, a1);
    }
#endif
    for (; i < n; i++) {
        acc[i] = (u16)(acc[i] + (u16)src[i]);
    }
}

/* Power-of-2 rounded average: dst[i] = (acc[i] + (1 << (shift - 1))) >> shift.
 * Uses hardware ARM64 NEON VRSHRN (rshrn) for shift in {3 (8f), 4 (16f), 5 (32f)} ->
 * 100% bit-exact to (sum + N/2) / N with ZERO division! */
void ml_neon_finalize_pow2_u16_to_u8(u8 *dst, const u16 *acc, u32 n, u32 shift) {
    u32 i = 0u;
    u32 half = (shift > 0u) ? (1u << (shift - 1u)) : 0u;
#if ML_USE_NEON
    if (shift == 3u) {
        for (; i + 16u <= n; i += 16u) {
            uint16x8_t a0 = vld1q_u16(acc + i);
            uint16x8_t a1 = vld1q_u16(acc + i + 8u);
            uint8x8_t  r0 = vrshrn_n_u16(a0, 3);
            uint8x8_t  r1 = vrshrn_n_u16(a1, 3);
            vst1q_u8(dst + i, vcombine_u8(r0, r1));
        }
    } else if (shift == 4u) {
        for (; i + 16u <= n; i += 16u) {
            uint16x8_t a0 = vld1q_u16(acc + i);
            uint16x8_t a1 = vld1q_u16(acc + i + 8u);
            uint8x8_t  r0 = vrshrn_n_u16(a0, 4);
            uint8x8_t  r1 = vrshrn_n_u16(a1, 4);
            vst1q_u8(dst + i, vcombine_u8(r0, r1));
        }
    } else if (shift == 5u) {
        for (; i + 16u <= n; i += 16u) {
            uint16x8_t a0 = vld1q_u16(acc + i);
            uint16x8_t a1 = vld1q_u16(acc + i + 8u);
            uint8x8_t  r0 = vrshrn_n_u16(a0, 5);
            uint8x8_t  r1 = vrshrn_n_u16(a1, 5);
            vst1q_u8(dst + i, vcombine_u8(r0, r1));
        }
    }
#endif
    for (; i < n; i++) {
        u32 v = ((u32)acc[i] + half) >> shift;
        dst[i] = (v > 255u) ? 255u : (u8)v;
    }
}

/* Arbitrary N-frame rounded integer average (used if partial capture < target N): (sum + N/2) / N */
void ml_neon_finalize_div_u16_to_u8(u8 *dst, const u16 *acc, u32 n, u32 divisor) {
    if (divisor == 0u) return;
    if (divisor == 8u)  { ml_neon_finalize_pow2_u16_to_u8(dst, acc, n, 3u); return; }
    if (divisor == 16u) { ml_neon_finalize_pow2_u16_to_u8(dst, acc, n, 4u); return; }
    if (divisor == 32u) { ml_neon_finalize_pow2_u16_to_u8(dst, acc, n, 5u); return; }
    u32 half = divisor >> 1;
    for (u32 i = 0u; i < n; i++) {
        u32 v = ((u32)acc[i] + half) / divisor;
        dst[i] = (v > 255u) ? 255u : (u8)v;
    }
}

/* Fast NEON frame luma sum/min/max telemetry */
void ml_neon_luma_stats_u8(const u8 *y, u32 n, u32 *sum_out, u8 *min_out, u8 *max_out) {
    u32 sum = 0u;
    u8 mn = 255u, mx = 0u;
    u32 i = 0u;
#if ML_USE_NEON
    if (n >= 16u) {
        uint32x4_t vsum = vdupq_n_u32(0u);
        uint8x16_t vmin = vdupq_n_u8(255u);
        uint8x16_t vmax = vdupq_n_u8(0u);
        for (; i + 16u <= n; i += 16u) {
            uint8x16_t v = vld1q_u8(y + i);
            vmin = vminq_u8(vmin, v);
            vmax = vmaxq_u8(vmax, v);
            vsum = vpadalq_u16(vsum, vpaddlq_u8(v));
        }
        sum = vaddvq_u32(vsum);
        mn  = vminvq_u8(vmin);
        mx  = vmaxvq_u8(vmax);
    }
#endif
    for (; i < n; i++) {
        u8 v = y[i];
        sum += v;
        if (v < mn) mn = v;
        if (v > mx) mx = v;
    }
    if (sum_out) *sum_out = sum;
    if (min_out) *min_out = mn;
    if (max_out) *max_out = mx;
}

/* =========================================================================
 * 2. Clean-Room Freestanding Baseline JPEG Decoder & Encoder (Pure Integer)
 * ========================================================================= */
static const u8 ML_ZZ[64] = {
     0,  1,  8, 16,  9,  2,  3, 10,
    17, 24, 32, 25, 18, 11,  4,  5,
    12, 19, 26, 33, 40, 48, 41, 34,
    27, 20, 13,  6,  7, 14, 21, 28,
    35, 42, 49, 56, 57, 50, 43, 36,
    29, 22, 15, 23, 30, 37, 44, 51,
    58, 59, 52, 45, 38, 31, 39, 46,
    53, 60, 61, 54, 47, 55, 62, 63
};

static const u8 ML_STD_Q_LUMA[64] = {
    16, 11, 10, 16, 24, 40, 51, 61,
    12, 12, 14, 19, 26, 58, 60, 55,
    14, 13, 16, 24, 40, 57, 69, 56,
    14, 17, 22, 29, 51, 87, 80, 62,
    18, 22, 37, 56, 68,109,103, 77,
    24, 35, 55, 64, 81,104,113, 92,
    49, 64, 78, 87,103,121,120,101,
    72, 92, 95, 98,112,100,103, 99
};

static const u8 ML_STD_Q_CHROMA[64] = {
    17, 18, 24, 47, 99, 99, 99, 99,
    18, 21, 26, 66, 99, 99, 99, 99,
    24, 26, 56, 99, 99, 99, 99, 99,
    47, 66, 99, 99, 99, 99, 99, 99,
    99, 99, 99, 99, 99, 99, 99, 99,
    99, 99, 99, 99, 99, 99, 99, 99,
    99, 99, 99, 99, 99, 99, 99, 99,
    99, 99, 99, 99, 99, 99, 99, 99
};

/* ITU-T T.81 Annex K standard Huffman tables */
static const u8 ML_DC_LUM_BITS[16] = { 0,1,5,1,1,1,1,1,1,0,0,0,0,0,0,0 };
static const u8 ML_DC_LUM_VALS[12] = { 0,1,2,3,4,5,6,7,8,9,10,11 };
static const u8 ML_DC_CHR_BITS[16] = { 0,3,1,1,1,1,1,1,1,1,1,0,0,0,0,0 };
static const u8 ML_DC_CHR_VALS[12] = { 0,1,2,3,4,5,6,7,8,9,10,11 };

static const u8 ML_AC_LUM_BITS[16] = { 0,2,1,3,3,2,4,3,5,5,4,4,0,0,1,125 };
static const u8 ML_AC_LUM_VALS[162] = {
    0x01,0x02,0x03,0x00,0x04,0x11,0x05,0x12,0x21,0x31,0x41,0x06,0x13,0x51,0x61,0x07,
    0x22,0x71,0x14,0x32,0x81,0x91,0xa1,0x08,0x23,0x42,0xb1,0xc1,0x15,0x52,0xd1,0xf0,
    0x24,0x33,0x62,0x72,0x82,0x09,0x0a,0x16,0x17,0x18,0x19,0x1a,0x25,0x26,0x27,0x28,
    0x29,0x2a,0x34,0x35,0x36,0x37,0x38,0x39,0x3a,0x43,0x44,0x45,0x46,0x47,0x48,0x49,
    0x4a,0x53,0x54,0x55,0x56,0x57,0x58,0x59,0x5a,0x63,0x64,0x65,0x66,0x67,0x68,0x69,
    0x6a,0x73,0x74,0x75,0x76,0x77,0x78,0x79,0x7a,0x83,0x84,0x85,0x86,0x87,0x88,0x89,
    0x8a,0x92,0x93,0x94,0x95,0x96,0x97,0x98,0x99,0x9a,0xa2,0xa3,0xa4,0xa5,0xa6,0xa7,
    0xa8,0xa9,0xaa,0xb2,0xb3,0xb4,0xb5,0xb6,0xb7,0xb8,0xb9,0xba,0xc2,0xc3,0xc4,0xc5,
    0xc6,0xc7,0xc8,0xc9,0xca,0xd2,0xd3,0xd4,0xd5,0xd6,0xd7,0xd8,0xd9,0xda,0xe1,0xe2,
    0xe3,0xe4,0xe5,0xe6,0xe7,0xe8,0xe9,0xea,0xf1,0xf2,0xf3,0xf4,0xf5,0xf6,0xf7,0xf8,
    0xf9,0xfa
};

static const u8 ML_AC_CHR_BITS[16] = { 0,2,1,2,4,4,3,4,7,5,4,4,0,1,2,119 };
static const u8 ML_AC_CHR_VALS[162] = {
    0x00,0x01,0x02,0x03,0x11,0x04,0x05,0x21,0x31,0x06,0x12,0x41,0x51,0x07,0x61,0x71,
    0x13,0x22,0x32,0x81,0x08,0x14,0x42,0x91,0xa1,0xb1,0xc1,0x09,0x23,0x33,0x52,0xf0,
    0x15,0x62,0x72,0xd1,0x0a,0x16,0x24,0x34,0xe1,0x25,0xf1,0x17,0x18,0x19,0x1a,0x26,
    0x27,0x28,0x29,0x2a,0x35,0x36,0x37,0x38,0x39,0x3a,0x43,0x44,0x45,0x46,0x47,0x48,
    0x49,0x4a,0x53,0x54,0x55,0x56,0x57,0x58,0x59,0x5a,0x63,0x64,0x65,0x66,0x67,0x68,
    0x69,0x6a,0x73,0x74,0x75,0x76,0x77,0x78,0x79,0x7a,0x82,0x83,0x84,0x85,0x86,0x87,
    0x88,0x89,0x8a,0x92,0x93,0x94,0x95,0x96,0x97,0x98,0x99,0x9a,0xa2,0xa3,0xa4,0xa5,
    0xa6,0xa7,0xa8,0xa9,0xaa,0xb2,0xb3,0xb4,0xb5,0xb6,0xb7,0xb8,0xb9,0xba,0xc2,0xc3,
    0xc4,0xc5,0xc6,0xc7,0xc8,0xc9,0xca,0xd2,0xd3,0xd4,0xd5,0xd6,0xd7,0xd8,0xd9,0xda,
    0xe2,0xe3,0xe4,0xe5,0xe6,0xe7,0xe8,0xe9,0xea,0xf2,0xf3,0xf4,0xf5,0xf6,0xf7,0xf8,
    0xf9,0xfa
};

static u32 ml_build_huff_dec(struct ml_huff_dec *h, const u8 bits16[16], const u8 *vals, u32 nvals) {
    ml_zero(h, (u32)sizeof(*h));
    u32 total = 0u;
    for (u32 i = 1u; i <= 16u; i++) {
        h->bits[i] = bits16[i - 1u];
        total += h->bits[i];
    }
    if (total > 256u || total > nvals) return ML_ERR_BAD_DHT;
    for (u32 i = 0u; i < total; i++) h->huffval[i] = vals[i];

    i32 code = 0;
    u32 idx = 0u;
    for (u32 len = 1u; len <= 16u; len++) {
        if (h->bits[len] == 0u) {
            h->maxcode[len] = -1;
            h->valoffset[len] = 0;
        } else {
            h->valoffset[len] = (i32)idx - code;
            for (u32 k = 0u; k < h->bits[len]; k++) {
                if (len <= 8u) {
                    u32 shift = 8u - len;
                    u32 base = (u32)code << shift;
                    u32 cnt = 1u << shift;
                    u16 entry = (u16)((len << 8) | h->huffval[idx]);
                    for (u32 j = 0u; j < cnt; j++) h->look_sym[base + j] = entry;
                }
                code++;
                idx++;
            }
            h->maxcode[len] = code - 1;
        }
        code <<= 1;
    }
    h->maxcode[17] = 0x7FFFFFFF;
    h->present = 1u;
    return ML_OK;
}

static void ml_build_huff_enc(struct ml_huff_enc *e, const u8 bits16[16], const u8 *vals) {
    ml_zero(e, (u32)sizeof(*e));
    u32 code = 0u, idx = 0u;
    for (u32 len = 1u; len <= 16u; len++) {
        for (u32 k = 0u; k < bits16[len - 1u]; k++) {
            u8 sym = vals[idx++];
            e->code[sym] = (u16)code;
            e->size[sym] = (u8)len;
            code++;
        }
        code <<= 1;
    }
}

u32 ml_jpeg_parse_header(struct ml_jpeg_dec *dec, const u8 *buf, u32 len) {
    if (!dec || !buf || len < 4u) return ML_ERR_BAD_ARG;
    ml_zero(dec, (u32)sizeof(*dec));
    dec->data = buf;
    dec->len  = len;

    u32 pos = 0u;
    if (buf[0] == 0xFFu && buf[1] == 0xD8u) {
        pos = 2u;
    } else if (buf[0] == 0xFFu && buf[1] == 0xDBu) {
        pos = 0u; /* Headerless BIONZ XR SOI */
    } else {
        return ML_ERR_NO_SOI;
    }

    int got_sof = 0, got_sos = 0;
    while (pos + 2u <= len) {
        while (pos < len && buf[pos] != 0xFFu) pos++;
        while (pos < len && buf[pos] == 0xFFu) pos++;
        if (pos >= len) break;
        u8 m = buf[pos++];
        if (m == 0xD9u) break;
        if (m == 0x00u || m == 0x01u || (m >= 0xD0u && m <= 0xD8u)) continue;
        if (pos + 2u > len) return ML_ERR_TRUNCATED;
        u32 seg_len = ((u32)buf[pos] << 8) | buf[pos + 1u];
        if (seg_len < 2u || pos + seg_len > len) return ML_ERR_TRUNCATED;
        const u8 *p = buf + pos + 2u;
        u32 plen = seg_len - 2u;

        if (m == 0xDBu) { /* DQT */
            u32 off = 0u;
            while (off < plen) {
                u8 pq_tq = p[off++];
                u8 pq = pq_tq >> 4, tq = pq_tq & 0x0Fu;
                if (tq >= 4u || pq > 1u) return ML_ERR_BAD_DQT;
                u32 need = pq ? 128u : 64u;
                if (off + need > plen) return ML_ERR_BAD_DQT;
                for (u32 k = 0u; k < 64u; k++) {
                    u16 qv = pq ? (u16)(((u16)p[off + 2u * k] << 8) | p[off + 2u * k + 1u]) : (u16)p[off + k];
                    dec->qt[tq][ML_ZZ[k]] = qv ? qv : 1u;
                }
                dec->qt_valid[tq] = 1u;
                off += need;
            }
        } else if (m == 0xC4u) { /* DHT */
            u32 off = 0u;
            while (off < plen) {
                if (off + 17u > plen) return ML_ERR_BAD_DHT;
                u8 tc_th = p[off++];
                u8 tc = tc_th >> 4, th = tc_th & 0x0Fu;
                if (tc > 1u || th >= 4u) return ML_ERR_BAD_DHT;
                const u8 *b16 = p + off;
                off += 16u;
                u32 nv = 0u;
                for (u32 i = 0u; i < 16u; i++) nv += b16[i];
                if (off + nv > plen) return ML_ERR_BAD_DHT;
                struct ml_huff_dec *dst = (tc == 0u) ? &dec->dc_huff[th] : &dec->ac_huff[th];
                u32 rc = ml_build_huff_dec(dst, b16, p + off, nv);
                if (rc != ML_OK) return rc;
                off += nv;
            }
        } else if (m == 0xDDu) { /* DRI */
            if (plen >= 2u) dec->restart_interval = (u16)(((u16)p[0] << 8) | p[1]);
        } else if (m == 0xC0u) { /* SOF0 Baseline */
            if (plen < 6u) return ML_ERR_UNSUP_SOF;
            u8 prec = p[0];
            dec->height = (u16)(((u16)p[1] << 8) | p[2]);
            dec->width  = (u16)(((u16)p[3] << 8) | p[4]);
            dec->ncomp  = p[5];
            if (prec != 8u || (dec->ncomp != 1u && dec->ncomp != 3u) ||
                dec->width == 0u || dec->height == 0u ||
                dec->width > ML_MAX_WIDTH || dec->height > ML_MAX_HEIGHT ||
                plen < 6u + 3u * (u32)dec->ncomp) {
                return ML_ERR_UNSUP_SOF;
            }
            dec->h_max = 1u; dec->v_max = 1u;
            for (u32 c = 0u; c < dec->ncomp; c++) {
                dec->comp[c].id     = p[6u + 3u * c];
                dec->comp[c].h_samp = p[7u + 3u * c] >> 4;
                dec->comp[c].v_samp = p[7u + 3u * c] & 0x0Fu;
                dec->comp[c].qt_id  = p[8u + 3u * c];
                if (dec->comp[c].h_samp == 0u || dec->comp[c].h_samp > 2u ||
                    dec->comp[c].v_samp == 0u || dec->comp[c].v_samp > 2u ||
                    dec->comp[c].qt_id >= 4u) {
                    return ML_ERR_UNSUP_SOF;
                }
                if (dec->comp[c].h_samp > dec->h_max) dec->h_max = dec->comp[c].h_samp;
                if (dec->comp[c].v_samp > dec->v_max) dec->v_max = dec->comp[c].v_samp;
            }
            dec->mcu_w  = (u16)(dec->h_max * 8u);
            dec->mcu_h  = (u16)(dec->v_max * 8u);
            dec->mcus_x = (dec->width  + dec->mcu_w - 1u) / dec->mcu_w;
            dec->mcus_y = (dec->height + dec->mcu_h - 1u) / dec->mcu_h;
            got_sof = 1;
        } else if (m == 0xC2u) {
            return ML_ERR_UNSUP_SOF; /* Progressive unsupported */
        } else if (m == 0xDAu) { /* SOS */
            if (!got_sof || plen < 1u) return ML_ERR_UNSUP_SOF;
            u8 ns = p[0];
            if (ns != dec->ncomp || plen < 1u + 2u * (u32)ns + 3u) return ML_ERR_UNSUP_SOF;
            for (u32 i = 0u; i < ns; i++) {
                u8 cid = p[1u + 2u * i];
                u8 td_ta = p[2u + 2u * i];
                for (u32 c = 0u; c < dec->ncomp; c++) {
                    if (dec->comp[c].id == cid) {
                        dec->comp[c].dc_tbl = td_ta >> 4;
                        dec->comp[c].ac_tbl = td_ta & 0x0Fu;
                    }
                }
            }
            dec->scan_off = pos + seg_len;
            got_sos = 1;
            break;
        }
        pos += seg_len;
    }
    if (!got_sof || !got_sos) return ML_ERR_TRUNCATED;

    /* Populate Annex-K fallback Huffman tables if omitted (e.g., MJPEG) */
    if (!dec->dc_huff[0].present) (void)ml_build_huff_dec(&dec->dc_huff[0], ML_DC_LUM_BITS, ML_DC_LUM_VALS, 12u);
    if (!dec->dc_huff[1].present) (void)ml_build_huff_dec(&dec->dc_huff[1], ML_DC_CHR_BITS, ML_DC_CHR_VALS, 12u);
    if (!dec->ac_huff[0].present) (void)ml_build_huff_dec(&dec->ac_huff[0], ML_AC_LUM_BITS, ML_AC_LUM_VALS, 162u);
    if (!dec->ac_huff[1].present) (void)ml_build_huff_dec(&dec->ac_huff[1], ML_AC_CHR_BITS, ML_AC_CHR_VALS, 162u);
    for (u32 c = 0u; c < dec->ncomp; c++) {
        if (!dec->qt_valid[dec->comp[c].qt_id]) return ML_ERR_BAD_DQT;
        if (dec->comp[c].dc_tbl >= 4u || !dec->dc_huff[dec->comp[c].dc_tbl].present) return ML_ERR_BAD_DHT;
        if (dec->comp[c].ac_tbl >= 4u || !dec->ac_huff[dec->comp[c].ac_tbl].present) return ML_ERR_BAD_DHT;
    }
    return ML_OK;
}

static inline void ml_br_fill(struct ml_jpeg_dec *d) {
    while (d->bit_cnt <= 56u && !d->hit_marker) {
        if (d->byte_pos >= d->len) {
            d->bit_buf = (d->bit_buf << 8);
            d->bit_cnt += 8u;
            continue;
        }
        u8 b = d->data[d->byte_pos++];
        if (b == 0xFFu) {
            if (d->byte_pos >= d->len) {
                d->hit_marker = 0xD9u;
                break;
            }
            u8 b2 = d->data[d->byte_pos++];
            if (b2 == 0x00u) {
                d->bit_buf = (d->bit_buf << 8) | 0xFFu;
                d->bit_cnt += 8u;
            } else {
                d->hit_marker = b2;
                break;
            }
        } else {
            d->bit_buf = (d->bit_buf << 8) | (u64)b;
            d->bit_cnt += 8u;
        }
    }
}

static inline u32 ml_br_get_bits(struct ml_jpeg_dec *d, u32 n) {
    if (n == 0u) return 0u;
    if (d->bit_cnt < n) ml_br_fill(d);
    if (d->bit_cnt < n) {
        u32 v = (u32)(d->bit_buf << (n - d->bit_cnt));
        d->bit_cnt = 0u;
        return v & ((1u << n) - 1u);
    }
    d->bit_cnt -= n;
    return (u32)(d->bit_buf >> d->bit_cnt) & ((1u << n) - 1u);
}

static inline i32 ml_extend_sign(u32 v, u32 s) {
    if (s == 0u) return 0;
    u32 vt = 1u << (s - 1u);
    return (v < vt) ? ((i32)v + (i32)((~0u << s) + 1u)) : (i32)v;
}

static i32 ml_huff_decode(struct ml_jpeg_dec *d, const struct ml_huff_dec *h) {
    if (d->bit_cnt < 16u) ml_br_fill(d);
    if (d->bit_cnt >= 8u) {
        u32 peek = (u32)(d->bit_buf >> (d->bit_cnt - 8u)) & 0xFFu;
        u16 ent = h->look_sym[peek];
        if (ent != 0u) {
            d->bit_cnt -= (u32)(ent >> 8);
            return (i32)(ent & 0xFFu);
        }
    }
    i32 code = 0;
    for (u32 len = 1u; len <= 16u; len++) {
        code = (code << 1) | (i32)ml_br_get_bits(d, 1u);
        if (code <= h->maxcode[len]) {
            i32 idx = code + h->valoffset[len];
            if (idx < 0 || idx >= 256) return -1;
            return (i32)h->huffval[idx];
        }
    }
    return -1;
}

/* Pure-integer 8x8 IDCT (exact 12-bit fixed-point cosine matrix, IEEE-1180 accurate, 0 float) */
static const i16 ML_IDCT_C[8][8] = {
    { 1448, 1448, 1448, 1448, 1448, 1448, 1448, 1448 },
    { 2009, 1703, 1138,  400, -400,-1138,-1703,-2009 },
    { 1892,  784, -784,-1892,-1892, -784,  784, 1892 },
    { 1703, -400,-2009,-1138, 1138, 2009,  400,-1703 },
    { 1448,-1448,-1448, 1448, 1448,-1448,-1448, 1448 },
    { 1138,-2009,  400, 1703,-1703, -400, 2009,-1138 },
    {  784,-1892, 1892, -784, -784, 1892,-1892,  784 },
    {  400,-1138, 1703,-2009, 2009,-1703, 1138, -400 }
};

static void ml_idct_8x8(const i32 coeff[64], u8 out[64]) {
    i32 tmp[64];
    for (u32 r = 0u; r < 8u; r++) {
        const i32 *src = coeff + r * 8u;
        for (u32 x = 0u; x < 8u; x++) {
            i32 s = 0;
            for (u32 u = 0u; u < 8u; u++) s += src[u] * (i32)ML_IDCT_C[u][x];
            tmp[r * 8u + x] = (s + 512) >> 10;
        }
    }
    for (u32 x = 0u; x < 8u; x++) {
        for (u32 y = 0u; y < 8u; y++) {
            i32 s = 0;
            for (u32 v = 0u; v < 8u; v++) s += tmp[v * 8u + x] * (i32)ML_IDCT_C[v][y];
            i32 px = ((s + 8192) >> 14) + 128;
            out[y * 8u + x] = ml_clamp_u8(px);
        }
    }
}

static void ml_fdct_8x8(const u8 in[64], i32 out[64]) {
    i32 tmp[64];
    for (u32 y = 0u; y < 8u; y++) {
        for (u32 u = 0u; u < 8u; u++) {
            i32 s = 0;
            for (u32 x = 0u; x < 8u; x++) s += ((i32)in[y * 8u + x] - 128) * (i32)ML_IDCT_C[u][x];
            tmp[y * 8u + u] = (s + (s >= 0 ? 512 : -512)) / 1024;
        }
    }
    for (u32 u = 0u; u < 8u; u++) {
        for (u32 v = 0u; v < 8u; v++) {
            i32 s = 0;
            for (u32 y = 0u; y < 8u; y++) s += tmp[y * 8u + u] * (i32)ML_IDCT_C[v][y];
            out[v * 8u + u] = (s + (s >= 0 ? 8192 : -8192)) / 16384;
        }
    }
}

static u32 ml_decode_block(struct ml_jpeg_dec *d, u32 ci, u8 out8x8[64]) {
    i32 blk[64];
    ml_zero(blk, (u32)sizeof(blk));
    const struct ml_comp *cp = &d->comp[ci];
    const u16 *qt = d->qt[cp->qt_id];

    i32 s = ml_huff_decode(d, &d->dc_huff[cp->dc_tbl]);
    if (s < 0 || s > 15) return ML_ERR_DECODE_SCAN;
    u32 bits = ml_br_get_bits(d, (u32)s);
    d->dc_pred[ci] += ml_extend_sign(bits, (u32)s);
    blk[0] = d->dc_pred[ci] * (i32)qt[0];

    u32 k = 1u;
    while (k < 64u) {
        i32 rs = ml_huff_decode(d, &d->ac_huff[cp->ac_tbl]);
        if (rs < 0) return ML_ERR_DECODE_SCAN;
        if (rs == 0x00) break;
        if (rs == 0xF0) { k += 16u; continue; }
        u32 run = (u32)(rs >> 4);
        u32 sz  = (u32)(rs & 0x0F);
        k += run;
        if (k >= 64u) return ML_ERR_DECODE_SCAN;
        u32 ab = ml_br_get_bits(d, sz);
        u32 nat = ML_ZZ[k];
        blk[nat] = ml_extend_sign(ab, sz) * (i32)qt[nat];
        k++;
    }
    ml_idct_8x8(blk, out8x8);
    return ML_OK;
}

u32 ml_jpeg_decode_444(struct ml_jpeg_dec *dec, u8 *out_y, u8 *out_cb, u8 *out_cr) {
    if (!dec || !out_y || !out_cb || !out_cr) return ML_ERR_BAD_ARG;
    dec->byte_pos = dec->scan_off;
    dec->bit_buf  = 0ULL;
    dec->bit_cnt  = 0u;
    dec->dc_pred[0] = dec->dc_pred[1] = dec->dc_pred[2] = 0;
    dec->mcu_since_rst = 0u;
    dec->hit_marker = 0u;

    u32 w = dec->width, h = dec->height;
    u8 blk[64];

    for (u32 my = 0u; my < dec->mcus_y; my++) {
        for (u32 mx = 0u; mx < dec->mcus_x; mx++) {
            if (dec->restart_interval > 0u && dec->mcu_since_rst == dec->restart_interval) {
                u8 had_rst = (dec->hit_marker >= 0xD0u && dec->hit_marker <= 0xD7u) ? 1u : 0u;
                dec->dc_pred[0] = dec->dc_pred[1] = dec->dc_pred[2] = 0;
                dec->bit_cnt = 0u;
                dec->bit_buf = 0ULL;
                dec->hit_marker = 0u;
                dec->mcu_since_rst = 0u;
                if (!had_rst) {
                    /* Resync past RSTn marker if not yet consumed by ml_br_fill */
                    while (dec->byte_pos + 1u < dec->len &&
                           !(dec->data[dec->byte_pos] == 0xFFu &&
                             dec->data[dec->byte_pos + 1u] >= 0xD0u &&
                             dec->data[dec->byte_pos + 1u] <= 0xD7u)) {
                        dec->byte_pos++;
                    }
                    if (dec->byte_pos + 2u <= dec->len) dec->byte_pos += 2u;
                }
            }

            for (u32 c = 0u; c < dec->ncomp; c++) {
                u8 hs = dec->comp[c].h_samp;
                u8 vs = dec->comp[c].v_samp;
                u32 sx = dec->h_max / hs;
                u32 sy = dec->v_max / vs;
                u8 *plane = (c == 0u) ? out_y : ((c == 1u) ? out_cb : out_cr);

                for (u32 bv = 0u; bv < vs; bv++) {
                    for (u32 bh = 0u; bh < hs; bh++) {
                        u32 rc = ml_decode_block(dec, c, blk);
                        if (rc != ML_OK) return rc;
                        u32 base_x = mx * dec->mcu_w + bh * 8u * sx;
                        u32 base_y = my * dec->mcu_h + bv * 8u * sy;
                        for (u32 py = 0u; py < 8u; py++) {
                            for (u32 dy = 0u; dy < sy; dy++) {
                                u32 gy = base_y + py * sy + dy;
                                if (gy >= h) continue;
                                u8 *row = plane + gy * w;
                                for (u32 px = 0u; px < 8u; px++) {
                                    u8 val = blk[py * 8u + px];
                                    for (u32 dx = 0u; dx < sx; dx++) {
                                        u32 gx = base_x + px * sx + dx;
                                        if (gx < w) row[gx] = val;
                                    }
                                }
                            }
                        }
                    }
                }
            }
            if (dec->ncomp == 1u) {
                /* Grayscale -> neutral chroma 128 */
                u32 y0 = my * dec->mcu_h, x0 = mx * dec->mcu_w;
                for (u32 dy = 0u; dy < dec->mcu_h && y0 + dy < h; dy++) {
                    u32 off = (y0 + dy) * w + x0;
                    for (u32 dx = 0u; dx < dec->mcu_w && x0 + dx < w; dx++) {
                        out_cb[off + dx] = 128u;
                        out_cr[off + dx] = 128u;
                    }
                }
            }
            dec->mcu_since_rst++;
        }
    }
    return ML_OK;
}

static inline void ml_bw_put_byte(struct ml_jpeg_enc *e, u8 b) {
    if (e->pos < e->cap) e->out[e->pos++] = b;
    else e->overflow = 1u;
}

static inline void ml_bw_put_bits(struct ml_jpeg_enc *e, u32 code, u32 nbits) {
    e->bit_buf = (e->bit_buf << nbits) | ((u64)code & ((1ULL << nbits) - 1ULL));
    e->bit_cnt += nbits;
    while (e->bit_cnt >= 8u) {
        e->bit_cnt -= 8u;
        u8 b = (u8)(e->bit_buf >> e->bit_cnt);
        ml_bw_put_byte(e, b);
        if (b == 0xFFu) ml_bw_put_byte(e, 0x00u);
    }
}

static void ml_bw_flush(struct ml_jpeg_enc *e) {
    if (e->bit_cnt > 0u) {
        u32 pad = 8u - e->bit_cnt;
        ml_bw_put_bits(e, (1u << pad) - 1u, pad);
    }
}

static inline u32 ml_bit_size(i32 v) {
    u32 a = (v < 0) ? (u32)(-v) : (u32)v;
    u32 s = 0u;
    while (a > 0u) { a >>= 1; s++; }
    return s;
}

static void ml_encode_block(struct ml_jpeg_enc *e, const u8 blk8x8[64], u32 ci, u32 tbl) {
    i32 dct[64];
    ml_fdct_8x8(blk8x8, dct);
    i32 qblk[64];
    for (u32 k = 0u; k < 64u; k++) {
        u32 nat = ML_ZZ[k];
        i32 c = dct[nat];
        u32 q = e->qt_enc[tbl][nat];
        i32 sign = (c < 0) ? -1 : 1;
        u32 mag = (c < 0) ? (u32)(-c) : (u32)c;
        u32 qv = (mag + (q >> 1)) / q;
        qblk[k] = (sign < 0) ? -(i32)qv : (i32)qv;
    }

    i32 diff = qblk[0] - e->dc_pred[ci];
    e->dc_pred[ci] = qblk[0];
    u32 s = ml_bit_size(diff);
    ml_bw_put_bits(e, e->dc_enc[tbl].code[s], e->dc_enc[tbl].size[s]);
    if (s > 0u) {
        u32 bits = (diff < 0) ? (u32)(diff + (1 << s) - 1) : (u32)diff;
        ml_bw_put_bits(e, bits, s);
    }

    u32 zero_run = 0u;
    for (u32 k = 1u; k < 64u; k++) {
        i32 v = qblk[k];
        if (v == 0) {
            zero_run++;
            continue;
        }
        while (zero_run >= 16u) {
            ml_bw_put_bits(e, e->ac_enc[tbl].code[0xF0], e->ac_enc[tbl].size[0xF0]);
            zero_run -= 16u;
        }
        u32 sz = ml_bit_size(v);
        u8 sym = (u8)((zero_run << 4) | sz);
        ml_bw_put_bits(e, e->ac_enc[tbl].code[sym], e->ac_enc[tbl].size[sym]);
        u32 bits = (v < 0) ? (u32)(v + (1 << sz) - 1) : (u32)v;
        ml_bw_put_bits(e, bits, sz);
        zero_run = 0u;
    }
    if (zero_run > 0u) {
        ml_bw_put_bits(e, e->ac_enc[tbl].code[0x00], e->ac_enc[tbl].size[0x00]);
    }
}

static void ml_emit_dht(struct ml_jpeg_enc *e, u8 tc_th, const u8 bits16[16], const u8 *vals, u32 nvals) {
    u32 slen = 2u + 1u + 16u + nvals;
    ml_bw_put_byte(e, 0xFFu); ml_bw_put_byte(e, 0xC4u);
    ml_bw_put_byte(e, (u8)(slen >> 8)); ml_bw_put_byte(e, (u8)(slen & 0xFFu));
    ml_bw_put_byte(e, tc_th);
    for (u32 i = 0u; i < 16u; i++) ml_bw_put_byte(e, bits16[i]);
    for (u32 i = 0u; i < nvals; i++) ml_bw_put_byte(e, vals[i]);
}

u32 ml_jpeg_encode_444(struct ml_jpeg_enc *enc,
                       const u8 *in_y, const u8 *in_cb, const u8 *in_cr,
                       u32 w, u32 h, u32 quality, u8 *out_buf, u32 out_cap, u32 *out_len) {
    if (!enc || !in_y || !in_cb || !in_cr || !out_buf || !out_len || w == 0u || h == 0u) return ML_ERR_BAD_ARG;
    ml_zero(enc, (u32)sizeof(*enc));
    enc->out = out_buf;
    enc->cap = out_cap;

    if (quality < 10u) quality = 10u;
    if (quality > 100u) quality = 100u;
    u32 scale = (quality < 50u) ? (5000u / quality) : (200u - 2u * quality);
    for (u32 i = 0u; i < 64u; i++) {
        u32 ql = ((u32)ML_STD_Q_LUMA[i] * scale + 50u) / 100u;
        u32 qc = ((u32)ML_STD_Q_CHROMA[i] * scale + 50u) / 100u;
        if (ql < 1u) ql = 1u;
        if (ql > 255u) ql = 255u;
        if (qc < 1u) qc = 1u;
        if (qc > 255u) qc = 255u;
        enc->qt_enc[0][i] = (u16)ql;
        enc->qt_enc[1][i] = (u16)qc;
    }
    ml_build_huff_enc(&enc->dc_enc[0], ML_DC_LUM_BITS, ML_DC_LUM_VALS);
    ml_build_huff_enc(&enc->dc_enc[1], ML_DC_CHR_BITS, ML_DC_CHR_VALS);
    ml_build_huff_enc(&enc->ac_enc[0], ML_AC_LUM_BITS, ML_AC_LUM_VALS);
    ml_build_huff_enc(&enc->ac_enc[1], ML_AC_CHR_BITS, ML_AC_CHR_VALS);

    /* SOI + APP0 JFIF */
    static const u8 jfif[] = { 0xFF,0xD8, 0xFF,0xE0, 0x00,0x10, 'J','F','I','F',0, 1,1, 0, 0,1, 0,1, 0,0 };
    for (u32 i = 0u; i < (u32)sizeof(jfif); i++) ml_bw_put_byte(enc, jfif[i]);

    /* DQT 0 (Luma) & DQT 1 (Chroma) */
    for (u32 t = 0u; t < 2u; t++) {
        ml_bw_put_byte(enc, 0xFFu); ml_bw_put_byte(enc, 0xDBu);
        ml_bw_put_byte(enc, 0x00u); ml_bw_put_byte(enc, 67u);
        ml_bw_put_byte(enc, (u8)t);
        for (u32 k = 0u; k < 64u; k++) ml_bw_put_byte(enc, (u8)enc->qt_enc[t][ML_ZZ[k]]);
    }

    /* SOF0 (Baseline 4:4:4 3-component YCbCr) */
    ml_bw_put_byte(enc, 0xFFu); ml_bw_put_byte(enc, 0xC0u);
    ml_bw_put_byte(enc, 0x00u); ml_bw_put_byte(enc, 17u);
    ml_bw_put_byte(enc, 8u);
    ml_bw_put_byte(enc, (u8)(h >> 8)); ml_bw_put_byte(enc, (u8)(h & 0xFFu));
    ml_bw_put_byte(enc, (u8)(w >> 8)); ml_bw_put_byte(enc, (u8)(w & 0xFFu));
    ml_bw_put_byte(enc, 3u);
    ml_bw_put_byte(enc, 1u); ml_bw_put_byte(enc, 0x11u); ml_bw_put_byte(enc, 0u);
    ml_bw_put_byte(enc, 2u); ml_bw_put_byte(enc, 0x11u); ml_bw_put_byte(enc, 1u);
    ml_bw_put_byte(enc, 3u); ml_bw_put_byte(enc, 0x11u); ml_bw_put_byte(enc, 1u);

    /* DHTs */
    ml_emit_dht(enc, 0x00u, ML_DC_LUM_BITS, ML_DC_LUM_VALS, 12u);
    ml_emit_dht(enc, 0x10u, ML_AC_LUM_BITS, ML_AC_LUM_VALS, 162u);
    ml_emit_dht(enc, 0x01u, ML_DC_CHR_BITS, ML_DC_CHR_VALS, 12u);
    ml_emit_dht(enc, 0x11u, ML_AC_CHR_BITS, ML_AC_CHR_VALS, 162u);

    /* SOS */
    static const u8 sos[] = { 0xFF,0xDA, 0x00,0x0C, 3, 1,0x00, 2,0x11, 3,0x11, 0,63,0 };
    for (u32 i = 0u; i < (u32)sizeof(sos); i++) ml_bw_put_byte(enc, sos[i]);

    u8 blk[64];
    for (u32 by = 0u; by < h; by += 8u) {
        for (u32 bx = 0u; bx < w; bx += 8u) {
            for (u32 c = 0u; c < 3u; c++) {
                const u8 *plane = (c == 0u) ? in_y : ((c == 1u) ? in_cb : in_cr);
                for (u32 py = 0u; py < 8u; py++) {
                    u32 gy = (by + py < h) ? (by + py) : (h - 1u);
                    const u8 *row = plane + gy * w;
                    for (u32 px = 0u; px < 8u; px++) {
                        u32 gx = (bx + px < w) ? (bx + px) : (w - 1u);
                        blk[py * 8u + px] = row[gx];
                    }
                }
                ml_encode_block(enc, blk, c, (c == 0u) ? 0u : 1u);
            }
        }
    }
    ml_bw_flush(enc);
    ml_bw_put_byte(enc, 0xFFu); ml_bw_put_byte(enc, 0xD9u);
    if (enc->overflow) return ML_ERR_OUT_OVERFLOW;
    *out_len = enc->pos;
    return ML_OK;
}

/* =========================================================================
 * 3. Smooth Reflection Multi-Frame Workspace (Zero Heap, Caller mmap Scratch)
 * ========================================================================= */
u64 ml_stack_ws_bytes(u32 w, u32 h) {
    u64 px = (u64)w * (u64)h;
    /* 3 x u16 accumulator planes (6 B/px) + 3 x u8 decode scratch planes (3 B/px) = 9 B/px */
    u64 need = px * 9ULL + 4096ULL;
    return (need + 4095ULL) & ~4095ULL;
}

u32 ml_stack_ws_init(struct ml_stack_ws *ws, void *mem, u64 mem_bytes, u32 w, u32 h, u32 n_target) {
    if (!ws || !mem || w == 0u || h == 0u || w > ML_MAX_WIDTH || h > ML_MAX_HEIGHT ||
        n_target == 0u || n_target > ML_MAX_FRAMES) {
        return ML_ERR_BAD_ARG;
    }
    u64 need = ml_stack_ws_bytes(w, h);
    if (mem_bytes < need) return ML_ERR_MMAP_FAIL;
    ml_zero(ws, (u32)sizeof(*ws));
    u32 px = w * h;
    ws->width    = w;
    ws->height   = h;
    ws->plane_px = px;
    ws->n_target = n_target;

    u8 *p = (u8 *)mem;
    ws->acc_y  = (u16 *)p; p += (u64)px * 2ULL;
    ws->acc_cb = (u16 *)p; p += (u64)px * 2ULL;
    ws->acc_cr = (u16 *)p; p += (u64)px * 2ULL;
    ws->tmp_y  = p;        p += (u64)px;
    ws->tmp_cb = p;        p += (u64)px;
    ws->tmp_cr = p;

    ml_zero(ws->acc_y,  px * 2u);
    ml_zero(ws->acc_cb, px * 2u);
    ml_zero(ws->acc_cr, px * 2u);
    return ML_OK;
}

u32 ml_stack_add_jpeg(struct ml_stack_ws *ws, const u8 *jpg_buf, u32 jpg_len) {
    if (!ws || !jpg_buf || ws->n_accum >= ML_MAX_FRAMES) return ML_ERR_BAD_ARG;
    u32 rc = ml_jpeg_parse_header(&ws->dec, jpg_buf, jpg_len);
    if (rc != ML_OK) return rc;
    if (ws->dec.width != ws->width || ws->dec.height != ws->height) return ML_ERR_DIM_MISMATCH;
    rc = ml_jpeg_decode_444(&ws->dec, ws->tmp_y, ws->tmp_cb, ws->tmp_cr);
    if (rc != ML_OK) return rc;
    ml_neon_accum_u8_to_u16(ws->acc_y,  ws->tmp_y,  ws->plane_px);
    ml_neon_accum_u8_to_u16(ws->acc_cb, ws->tmp_cb, ws->plane_px);
    ml_neon_accum_u8_to_u16(ws->acc_cr, ws->tmp_cr, ws->plane_px);
    ws->n_accum++;
    return ML_OK;
}

u32 ml_stack_finish_jpeg(struct ml_stack_ws *ws, u32 quality, u8 *out_buf, u32 out_cap, u32 *out_len) {
    if (!ws || ws->n_accum == 0u) return ML_ERR_NO_FRAMES;
    ml_neon_finalize_div_u16_to_u8(ws->tmp_y,  ws->acc_y,  ws->plane_px, ws->n_accum);
    ml_neon_finalize_div_u16_to_u8(ws->tmp_cb, ws->acc_cb, ws->plane_px, ws->n_accum);
    ml_neon_finalize_div_u16_to_u8(ws->tmp_cr, ws->acc_cr, ws->plane_px, ws->n_accum);
    return ml_jpeg_encode_444(&ws->enc, ws->tmp_y, ws->tmp_cb, ws->tmp_cr,
                              ws->width, ws->height, quality, out_buf, out_cap, out_len);
}

/* =========================================================================
 * 4. Holy-Grail Day-to-Night Exposure-Ramping State Machine (Pure Integer)
 * ========================================================================= */

/* Pure-integer log2 approximation in millistops: returns ~1000 * log2(x / ref) (supports +-24 stops) */
static i32 ml_ratio_to_mev(u32 x, u32 ref) {
    if (x == 0u) return -24000;
    if (ref == 0u) return 0;
    i32 ev = 0;
    u64 a = (u64)x << 8;
    u64 b = (u64)ref << 8;
    while (a >= (b << 1) && ev < 24000)  { b <<= 1; ev += 1000; }
    while (a < b && ev > -24000)         { a <<= 1; ev -= 1000; }
    /* Linear interpolation in [1.0, 2.0): fractional part in millistops */
    if (b > 0ULL && a > b) {
        u64 frac = ((a - b) * 1000ULL) / b;
        if (frac > 999ULL) frac = 999ULL;
        ev += (i32)frac;
    }
    return ev;
}

/* Evaluate exposure error from Sony's 128-bin Zero-DMA HW Histogram.
 * Positive return (mEV) means scene is TOO DARK (need brighter +1/3 EV);
 * Negative return (mEV) means scene is TOO BRIGHT (need darker -1/3 EV). */
i32 ml_hwhist_eval_err_mev(const u16 hist128[128], u32 *mean_y_q8_out, u32 *clip_permille_out) {
    u64 tot = 0ULL, wsum = 0ULL, clip = 0ULL;
    for (u32 b = 0u; b < 128u; b++) {
        u64 c = (u64)hist128[b];
        u64 lv = (u64)(b * 2u + 1u);
        tot  += c;
        wsum += c * lv;
        if (b >= 124u) clip += c;
    }
    if (tot == 0ULL) {
        if (mean_y_q8_out) *mean_y_q8_out = ML_HG_TARGET_LUMA_Q8;
        if (clip_permille_out) *clip_permille_out = 0u;
        return 0;
    }
    u32 mean_q8 = (u32)((wsum << 8) / tot);
    u32 clip_pm = (u32)((clip * 1000ULL) / tot);
    if (mean_y_q8_out) *mean_y_q8_out = mean_q8;
    if (clip_permille_out) *clip_permille_out = clip_pm;

    /* Protect highlights if >3.5% clipped (sunrise sun disc guard) */
    if (clip_pm > 35u) return -600;
    /* Return +mEV when mean_q8 < target (need brighter), -mEV when mean_q8 > target */
    return ml_ratio_to_mev(ML_HG_TARGET_LUMA_Q8, mean_q8 ? mean_q8 : 1u);
}

/* Map live shutter fraction (sn/sd seconds) to approximate 1/3-EV index (0=1/8000s .. 54=30s) */
static u32 ml_shutter_to_idx(u32 sn, u32 sd) {
    if (sn == 0u || sd == 0u) return 24u; /* 1/30s safe default */
    if (sn >= 30u * sd) return ML_HG_SHUTTER_30S_IDX;
    /* Reference: 1/8000s = 125 us. Compute ev above 1/8000s in 1/3-EV steps. */
    i32 mev = ml_ratio_to_mev(sn * 8000u, sd);
    if (mev <= 0) return 0u;
    u32 idx = (u32)((mev + 166) / 333);
    return (idx > ML_HG_SHUTTER_30S_IDX) ? ML_HG_SHUTTER_30S_IDX : idx;
}

/* Pure-integer 1/3-EV Bulb progression above 30s (30s * 2^(k/3)) */
static const u16 ML_BULB_RAMP_SEC[7] = { 32u, 40u, 50u, 64u, 80u, 100u, 120u };

static u32 ml_next_bulb_sec(u32 cur_sec, i32 dir) {
    if (dir > 0) {
        for (u32 i = 0u; i < 7u; i++) {
            if (ML_BULB_RAMP_SEC[i] > cur_sec) return ML_BULB_RAMP_SEC[i];
        }
        return ML_HG_MAX_BULB_SEC;
    }
    for (i32 i = 6; i >= 0; i--) {
        if (ML_BULB_RAMP_SEC[i] < cur_sec) return ML_BULB_RAMP_SEC[i];
    }
    return 0u; /* Exit Bulb back to <=30s normal shutter */
}

void ml_hg_init(struct ml_hg_sm *sm, u32 is_sunrise, u32 exp_mode,
                u32 init_ev_idx, u32 init_iso_idx, u32 shutter_num, u32 shutter_den) {
    ml_zero(sm, (u32)sizeof(*sm));
    sm->active           = 1u;
    sm->is_sunrise       = is_sunrise ? 1u : 0u;
    sm->base_interval_ms = 4000u;
    sm->exp_mode         = exp_mode;
    sm->ev_idx           = (init_ev_idx <= 40u) ? init_ev_idx : 20u;
    sm->iso_idx          = (init_iso_idx >= 1u && init_iso_idx <= 41u) ? init_iso_idx : ML_HG_ISO_MIN_IDX;
    sm->shutter_idx      = ml_shutter_to_idx(shutter_num, shutter_den);
    if (shutter_den > 0u && shutter_num > 30u * shutter_den) {
        sm->bulb_active = 1u;
        u32 bs = shutter_num / shutter_den;
        sm->bulb_sec = (bs > ML_HG_MAX_BULB_SEC) ? ML_HG_MAX_BULB_SEC : ((bs < 32u) ? 32u : bs);
    }
}

void ml_hg_step(struct ml_hg_sm *sm, const u16 hist128[128], i32 temp_c, struct ml_hg_action *act) {
    ml_zero(act, (u32)sizeof(*act));
    act->new_ev_idx  = sm->ev_idx;
    act->new_iso_idx = sm->iso_idx;
    act->bulb_sec    = sm->bulb_sec;
    act->interval_ms = sm->base_interval_ms;
    sm->last_temp_c  = temp_c;
    sm->frame_idx++;

    /* Thermal guard: >=55C hard abort; >=45C double cooldown & pause further Bulb expansion */
    if (temp_c >= ML_TEMP_ABORT_C) {
        act->thermal_abort = 1u;
        sm->active = 0u;
        return;
    }
    if (temp_c >= ML_TEMP_THROTTLE_C) {
        act->thermal_throttled = 1u;
        sm->thermal_pauses++;
        act->interval_ms = sm->base_interval_ms * 2u;
    }
    if (sm->bulb_active && sm->bulb_sec > 0u) {
        u32 min_iv = sm->bulb_sec * 1000u + 2000u;
        if (act->interval_ms < min_iv) act->interval_ms = min_iv;
    }

    u32 mean_q8 = 0u, clip_pm = 0u;
    i32 raw_err = ml_hwhist_eval_err_mev(hist128, &mean_q8, &clip_pm);

    /* EMA smoothing (alpha = 0.25) so transient car headlights / clouds cannot cause flicker */
    if (sm->frame_idx == 1u) sm->filt_err_mev = raw_err;
    else sm->filt_err_mev = (3 * sm->filt_err_mev + raw_err) / 4;

    if (sm->cooldown_frames > 0u) sm->cooldown_frames--;

    /* Hysteresis deadband: do NOT step if within +-ML_HG_DEADBAND_MEV */
    i32 dir = 0;
    if (sm->filt_err_mev >= ML_HG_DEADBAND_MEV) dir = +1;
    else if (sm->filt_err_mev <= -ML_HG_DEADBAND_MEV) dir = -1;
    if (dir == 0) return;

    /* Directional bias & reversal hysteresis: prevent oscillation / flicker */
    if (sm->last_step_dir != 0 && dir != sm->last_step_dir) {
        /* Require stronger error (>= 1.5x deadband) AND cooldown == 0 before reversing */
        i32 rev_thr = (ML_HG_DEADBAND_MEV * 3) / 2;
        if (sm->cooldown_frames > 0u ||
            (dir > 0 && sm->filt_err_mev < rev_thr) ||
            (dir < 0 && sm->filt_err_mev > -rev_thr)) {
            return;
        }
    }

    /* Apply AT MOST ONE 1/3-EV step per frame (zero exposure flicker!) */
    if (dir > 0) {
        /* Need BRIGHTER (+1/3 EV — Sunset progression):
         * Manual (exp_mode==3): Shutter up to 30s -> Auto-Bulb PID 0x4159 (>30s, if temp < 45C) -> ISO
         * Auto/Av (exp_mode!=3): EV Comp up -> Auto-Bulb PID 0x4159 if maxed */
        if (sm->exp_mode == 3u) {
            if (!sm->bulb_active && sm->shutter_idx < ML_HG_SHUTTER_30S_IDX) {
                sm->shutter_idx++;
                act->kind = ML_HG_ACT_SHUTTER_STEP;
                act->delta_step = +1;
            } else if (!act->thermal_throttled &&
                       ((!sm->bulb_active && sm->shutter_idx >= ML_HG_SHUTTER_30S_IDX) ||
                        (sm->bulb_active && sm->bulb_sec < ML_HG_MAX_BULB_SEC))) {
                u32 next_b = ml_next_bulb_sec(sm->bulb_active ? sm->bulb_sec : 30u, +1);
                if (!sm->bulb_active) sm->bulb_handoffs++;
                sm->bulb_active = 1u;
                sm->bulb_sec = next_b;
                act->kind = ML_HG_ACT_BULB_SET;
                act->delta_step = +1;
                act->bulb_sec = next_b;
                u32 min_iv = next_b * 1000u + 2000u;
                if (act->interval_ms < min_iv) act->interval_ms = min_iv;
            } else if (sm->iso_idx < ML_HG_ISO_MAX_IDX) {
                sm->iso_idx++;
                act->kind = ML_HG_ACT_ISO_STEP;
                act->delta_step = +1;
                act->new_iso_idx = sm->iso_idx;
            }
        } else {
            if (sm->ev_idx < ML_HG_EV_MAX_IDX) {
                sm->ev_idx++;
                act->kind = ML_HG_ACT_EV_STEP;
                act->delta_step = +1;
                act->new_ev_idx = sm->ev_idx;
            } else if (!act->thermal_throttled && sm->bulb_sec < ML_HG_MAX_BULB_SEC) {
                u32 next_b = ml_next_bulb_sec(sm->bulb_active ? sm->bulb_sec : 30u, +1);
                if (!sm->bulb_active) sm->bulb_handoffs++;
                sm->bulb_active = 1u;
                sm->bulb_sec = next_b;
                act->kind = ML_HG_ACT_BULB_SET;
                act->delta_step = +1;
                act->bulb_sec = next_b;
                u32 min_iv = next_b * 1000u + 2000u;
                if (act->interval_ms < min_iv) act->interval_ms = min_iv;
            }
        }
    } else {
        /* Need DARKER (-1/3 EV — Sunrise progression):
         * Unwind ISO -> Unwind Bulb (>30s) -> Disarm Bulb (<=30s) -> Faster Shutter / Lower EV */
        if (sm->exp_mode == 3u) {
            if (sm->iso_idx > ML_HG_ISO_MIN_IDX) {
                sm->iso_idx--;
                act->kind = ML_HG_ACT_ISO_STEP;
                act->delta_step = -1;
                act->new_iso_idx = sm->iso_idx;
            } else if (sm->bulb_active) {
                u32 next_b = ml_next_bulb_sec(sm->bulb_sec, -1);
                if (next_b == 0u) {
                    sm->bulb_active = 0u;
                    sm->bulb_sec = 0u;
                    sm->shutter_idx = ML_HG_SHUTTER_30S_IDX;
                    act->kind = ML_HG_ACT_BULB_DISARM;
                    act->delta_step = -1;
                    act->bulb_sec = 0u;
                } else {
                    sm->bulb_sec = next_b;
                    act->kind = ML_HG_ACT_BULB_SET;
                    act->delta_step = -1;
                    act->bulb_sec = next_b;
                    u32 min_iv = next_b * 1000u + 2000u;
                    if (act->interval_ms < min_iv) act->interval_ms = min_iv;
                }
            } else if (sm->shutter_idx > ML_HG_SHUTTER_MIN_IDX) {
                sm->shutter_idx--;
                act->kind = ML_HG_ACT_SHUTTER_STEP;
                act->delta_step = -1;
            }
        } else {
            if (sm->bulb_active) {
                u32 next_b = ml_next_bulb_sec(sm->bulb_sec, -1);
                if (next_b == 0u) {
                    sm->bulb_active = 0u;
                    sm->bulb_sec = 0u;
                    act->kind = ML_HG_ACT_BULB_DISARM;
                    act->delta_step = -1;
                } else {
                    sm->bulb_sec = next_b;
                    act->kind = ML_HG_ACT_BULB_SET;
                    act->delta_step = -1;
                    act->bulb_sec = next_b;
                }
            } else if (sm->ev_idx > ML_HG_EV_MIN_IDX) {
                sm->ev_idx--;
                act->kind = ML_HG_ACT_EV_STEP;
                act->delta_step = -1;
                act->new_ev_idx = sm->ev_idx;
            }
        }
    }

    if (act->kind != ML_HG_ACT_NONE) {
        /* Subtract the applied 1/3-EV step from the filter accumulator for smooth settling */
        sm->filt_err_mev -= (dir * ML_HG_STEP_MEV);
        if (sm->last_step_dir != 0 && sm->last_step_dir != dir) {
            sm->cooldown_frames = ML_HG_REV_COOLDOWN;
        }
        sm->last_step_dir = dir;
        sm->total_steps++;
    }
}

/* =========================================================================
 * 5. Focus-Bracketed Hypertimelapse State Machine
 * ========================================================================= */
void ml_htl_init(struct ml_htl_sm *sm, u32 total_frames, u32 interval_ms,
                 u32 focus_dir, u32 focus_step_units, u32 lens_id) {
    ml_zero(sm, (u32)sizeof(*sm));
    sm->active           = 1u;
    sm->total_frames     = total_frames ? total_frames : 24u;
    sm->interval_ms      = interval_ms  ? interval_ms  : 2000u;
    sm->focus_dir        = focus_dir ? 1u : 0u;
    sm->focus_step_units = (focus_step_units >= 1u && focus_step_units <= 64u) ? focus_step_units : 4u;
    sm->stored_lens_id   = lens_id;
}

u32 ml_htl_should_step(struct ml_htl_sm *sm, u32 cur_lens_id, i32 temp_c, u32 *out_interval_ms) {
    if (!sm || !sm->active) return ML_ERR_BAD_ARG;
    if (temp_c >= ML_TEMP_ABORT_C) { sm->active = 0u; return ML_ERR_THERMAL_ABORT; }
    if (sm->stored_lens_id != 0u && cur_lens_id != sm->stored_lens_id) {
        sm->active = 0u;
        return ML_ERR_LENS_CHANGED;
    }
    u32 iv = sm->interval_ms;
    if (temp_c >= ML_TEMP_THROTTLE_C) iv *= 2u;
    if (out_interval_ms) *out_interval_ms = iv;
    sm->frame_idx++;
    if (sm->frame_idx >= sm->total_frames) sm->active = 0u;
    return ML_OK;
}
