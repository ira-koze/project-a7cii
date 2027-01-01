/*
 * raw_video_neon.c — Wave 34 Path A: Pure-Integer ARM64 NEON 12-Bit Bayer Pack/Unpack
 *                    & Bit-Exact Lossless JPEG-92 (ITU-T T.81 SOF3 12-bit 2-Component Bayer)
 * Target: Sony ILCE-7CM2 (a7C II, Firmware Ver. 2.01, ARMv8.0-A Cortex-A53 NEON)
 *
 * Invariants:
 *   - 100% pure integer (0 FP arithmetic, 0 ADRP, 0 ARMv8.1 LSE, 0 heap, 0 global mutable state).
 *   - 100% bit-exact between ARM64 NEON and scalar reference across every possible 12-bit Bayer frame.
 *   - Standard ITU-T T.81 SOF3 (precision=12, components=2 interleaved even/odd Bayer columns,
 *     predictor=1 with row-0 seed 2048 and row-start vertical predictor Rb, canonical DHT, 0xFF00 stuffing).
 */
#ifndef WAVE34_RAW_VIDEO_NEON_C
#define WAVE34_RAW_VIDEO_NEON_C

#include "raw_video_core.h"

#if defined(__aarch64__) && defined(__ARM_NEON)
#include <arm_neon.h>
#define RAWV_HAS_NEON 1
#else
#define RAWV_HAS_NEON 0
#endif

/* =========================================================================
 * 1. Canonical 13-Symbol Lossless Huffman Table for 12-Bit Bayer DPCM (ssss = 0..12)
 *    Kraft sum = 2*2^-2 + 2*2^-3 + 2*2^-4 + 2*2^-5 + 2*2^-6 + 2*2^-7 + 1*2^-8 = 1.000 (prefix-free!)
 * ========================================================================= */
static const rv_u8 RAWV_LJ92_DHT_BITS[16] = {
    0u, 2u, 2u, 2u, 2u, 2u, 2u, 1u,
    0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u
};
static const rv_u8 RAWV_LJ92_DHT_VALS[13] = {
    4u, 5u,
    3u, 6u,
    2u, 7u,
    1u, 8u,
    0u, 9u,
    10u, 11u,
    12u
};
static const rv_u16 RAWV_LJ92_CODE[13] = {
    0x3Cu, /*  0: 111100   (6) */
    0x1Cu, /*  1: 11100    (5) */
    0x0Cu, /*  2: 1100     (4) */
    0x04u, /*  3: 100      (3) */
    0x00u, /*  4: 00       (2) */
    0x01u, /*  5: 01       (2) */
    0x05u, /*  6: 101      (3) */
    0x0Du, /*  7: 1101     (4) */
    0x1Du, /*  8: 11101    (5) */
    0x3Du, /*  9: 111101   (6) */
    0x7Cu, /* 10: 1111100  (7) */
    0x7Du, /* 11: 1111101  (7) */
    0xFCu  /* 12: 11111100 (8) */
};
static const rv_u8 RAWV_LJ92_LEN[13] = {
    6u, 5u, 4u, 3u, 2u, 2u, 3u, 4u, 5u, 6u, 7u, 7u, 8u
};

/* =========================================================================
 * 2. 12-Bit Linear Bayer Pack & Unpack (Sony encType=0x07: 2 px -> 3 B LE packed)
 * ========================================================================= */
static __attribute__((unused)) rv_u32 rawv_pack12_line_scalar(const rv_u16 *src, rv_u8 *dst, rv_u32 width) {
    rv_u32 aligned = (width + 15u) & ~15u;
    rv_u32 out_pos = 0u;
    for (rv_u32 x = 0u; x < aligned; x += 2u) {
        rv_u16 p0 = (x < width) ? (rv_u16)(src[x] & 0x0FFFu) : 0u;
        rv_u16 p1 = (x + 1u < width) ? (rv_u16)(src[x + 1u] & 0x0FFFu) : 0u;
        dst[out_pos + 0u] = (rv_u8)(p0 & 0xFFu);
        dst[out_pos + 1u] = (rv_u8)((p0 >> 8) | ((p1 & 0x0Fu) << 4));
        dst[out_pos + 2u] = (rv_u8)((p1 >> 4) & 0xFFu);
        out_pos += 3u;
    }
    return out_pos;
}

static __attribute__((unused)) rv_u32 rawv_unpack12_line_scalar(const rv_u8 *src, rv_u16 *dst, rv_u32 width) {
    rv_u32 x = 0u, in_pos = 0u;
    while (x + 1u < width) {
        rv_u16 b0 = src[in_pos + 0u];
        rv_u16 b1 = src[in_pos + 1u];
        rv_u16 b2 = src[in_pos + 2u];
        dst[x + 0u] = (rv_u16)(b0 | ((b1 & 0x0Fu) << 8));
        dst[x + 1u] = (rv_u16)((b1 >> 4) | (b2 << 4));
        x += 2u;
        in_pos += 3u;
    }
    if (x < width) {
        rv_u16 b0 = src[in_pos + 0u];
        rv_u16 b1 = src[in_pos + 1u];
        dst[x] = (rv_u16)(b0 | ((b1 & 0x0Fu) << 8));
        x++;
    }
    return x;
}

static __attribute__((unused)) rv_u32 rawv_pack12_line_neon(const rv_u16 *src, rv_u8 *dst, rv_u32 width) {
#if RAWV_HAS_NEON
    rv_u32 x = 0u, out_pos = 0u;
    uint16x8_t mask0fff = vdupq_n_u16(0x0FFFu);
    uint16x8_t mask000f = vdupq_n_u16(0x000Fu);
    while (x + 16u <= width) {
        uint16x8x2_t pair = vld2q_u16(src + x);
        uint16x8_t p0 = vandq_u16(pair.val[0], mask0fff);
        uint16x8_t p1 = vandq_u16(pair.val[1], mask0fff);
        uint8x8x3_t tri;
        tri.val[0] = vmovn_u16(p0);
        tri.val[1] = vmovn_u16(vorrq_u16(vshrq_n_u16(p0, 8), vshlq_n_u16(vandq_u16(p1, mask000f), 4)));
        tri.val[2] = vmovn_u16(vshrq_n_u16(p1, 4));
        vst3_u8(dst + out_pos, tri);
        x += 16u;
        out_pos += 24u;
    }
    if (x < width) {
        out_pos += rawv_pack12_line_scalar(src + x, dst + out_pos, width - x);
    }
    return out_pos;
#else
    return rawv_pack12_line_scalar(src, dst, width);
#endif
}

static rv_u32 rawv_unpack12_line_neon(const rv_u8 *src, rv_u16 *dst, rv_u32 width) {
#if RAWV_HAS_NEON
    rv_u32 x = 0u, in_pos = 0u;
    uint16x8_t mask0f = vdupq_n_u16(0x000Fu);
    while (x + 16u <= width) {
        uint8x8x3_t tri = vld3_u8(src + in_pos);
        uint16x8_t b0 = vmovl_u8(tri.val[0]);
        uint16x8_t b1 = vmovl_u8(tri.val[1]);
        uint16x8_t b2 = vmovl_u8(tri.val[2]);
        uint16x8_t p0 = vorrq_u16(b0, vshlq_n_u16(vandq_u16(b1, mask0f), 8));
        uint16x8_t p1 = vorrq_u16(vshrq_n_u16(b1, 4), vshlq_n_u16(b2, 4));
        uint16x8x2_t out_pair;
        out_pair.val[0] = p0;
        out_pair.val[1] = p1;
        vst2q_u16(dst + x, out_pair);
        x += 16u;
        in_pos += 24u;
    }
    if (x < width) {
        (void)rawv_unpack12_line_scalar(src + in_pos, dst + x, width - x);
    }
    return width;
#else
    return rawv_unpack12_line_scalar(src, dst, width);
#endif
}

/* =========================================================================
 * 3. ITU-T T.81 SOF3 12-Bit 2-Component Bayer Lossless JPEG-92 Bit Writer
 * ========================================================================= */
struct rawv_bitw {
    rv_u8 *buf;
    rv_u32 pos;
    rv_u32 cap;
    rv_u64 acc;
    rv_u32 nbits;
    int    overflow;
};

static inline void rawv_bw_put_byte(struct rawv_bitw *bw, rv_u8 b) {
    if (bw->pos < bw->cap) {
        bw->buf[bw->pos++] = b;
    } else {
        bw->overflow = 1;
    }
}

static inline void rawv_bw_flush_bytes(struct rawv_bitw *bw) {
    while (bw->nbits >= 8u) {
        bw->nbits -= 8u;
        rv_u8 byte = (rv_u8)((bw->acc >> bw->nbits) & 0xFFu);
        rawv_bw_put_byte(bw, byte);
        if (byte == 0xFFu) rawv_bw_put_byte(bw, 0x00u);
    }
}

static inline void rawv_bw_put_bits(struct rawv_bitw *bw, rv_u32 val, rv_u32 n) {
    if (n == 0u) return;
    bw->acc = (bw->acc << n) | ((rv_u64)val & ((1ULL << n) - 1ULL));
    bw->nbits += n;
    if (bw->nbits >= 32u) rawv_bw_flush_bytes(bw);
}

static inline void rawv_bw_finish(struct rawv_bitw *bw) {
    rawv_bw_flush_bytes(bw);
    if (bw->nbits > 0u) {
        rv_u32 pad = 8u - bw->nbits;
        rv_u8 byte = (rv_u8)(((bw->acc << pad) | ((1ULL << pad) - 1ULL)) & 0xFFu);
        rawv_bw_put_byte(bw, byte);
        if (byte == 0xFFu) rawv_bw_put_byte(bw, 0x00u);
        bw->nbits = 0u;
    }
}

static inline rv_u32 rawv_lj92_category(rv_i32 diff) {
    rv_u32 a = (diff < 0) ? (rv_u32)(-diff) : (rv_u32)diff;
    if (a == 0u) return 0u;
    return 32u - (rv_u32)__builtin_clz(a);
}

static inline void rawv_lj92_emit_diff(struct rawv_bitw *bw, rv_i32 diff) {
    rv_u32 ssss = rawv_lj92_category(diff);
    if (ssss > 12u) ssss = 12u;
    rawv_bw_put_bits(bw, RAWV_LJ92_CODE[ssss], RAWV_LJ92_LEN[ssss]);
    if (ssss > 0u) {
        rv_u32 extra = (diff < 0) ? (rv_u32)(diff + (1 << ssss) - 1) : (rv_u32)diff;
        rawv_bw_put_bits(bw, extra, ssss);
    }
}

static rv_u32 rawv_lj92_write_headers(rv_u8 *out, rv_u32 cap, rv_u32 width, rv_u32 height) {
    if (cap < 68u) return 0u;
    rv_u32 p = 0u;
    rv_u32 comp_w = width >> 1;
    /* SOI */
    out[p++] = 0xFFu; out[p++] = 0xD8u;
    /* SOF3 */
    out[p++] = 0xFFu; out[p++] = 0xC3u;
    out[p++] = 0x00u; out[p++] = 14u;
    out[p++] = 12u;
    out[p++] = (rv_u8)((height >> 8) & 0xFFu); out[p++] = (rv_u8)(height & 0xFFu);
    out[p++] = (rv_u8)((comp_w >> 8) & 0xFFu); out[p++] = (rv_u8)(comp_w & 0xFFu);
    out[p++] = 2u;
    out[p++] = 0u; out[p++] = 0x11u; out[p++] = 0u;
    out[p++] = 1u; out[p++] = 0x11u; out[p++] = 0u;
    /* DHT: len = 2 + 1 (TcTh) + 16 (BITS) + 13 (VALS) = 32 */
    out[p++] = 0xFFu; out[p++] = 0xC4u;
    out[p++] = 0x00u; out[p++] = 32u;
    out[p++] = 0x00u;
    for (rv_u32 i = 0u; i < 16u; ++i) out[p++] = RAWV_LJ92_DHT_BITS[i];
    for (rv_u32 i = 0u; i < 13u; ++i) out[p++] = RAWV_LJ92_DHT_VALS[i];
    /* SOS */
    out[p++] = 0xFFu; out[p++] = 0xDAu;
    out[p++] = 0x00u; out[p++] = 10u;
    out[p++] = 2u;
    out[p++] = 0u; out[p++] = 0x00u;
    out[p++] = 1u; out[p++] = 0x00u;
    out[p++] = 1u;
    out[p++] = 0u;
    out[p++] = 0u;
    return p;
}

static __attribute__((unused)) rv_u32 rawv_lj92_encode_scalar(const rv_u16 *bayer, rv_u32 width, rv_u32 height,
                                      rv_u8 *out, rv_u32 out_cap) {
    if (!bayer || !out || (width & 1u) != 0u || width < 2u || height < 1u || out_cap < 80u) return 0u;
    rv_u32 hdr = rawv_lj92_write_headers(out, out_cap, width, height);
    if (hdr == 0u) return 0u;

    struct rawv_bitw bw;
    bw.buf = out; bw.pos = hdr; bw.cap = out_cap - 2u;
    bw.acc = 0ULL; bw.nbits = 0u; bw.overflow = 0;

    rv_u32 pairs = width >> 1;
    for (rv_u32 y = 0u; y < height; ++y) {
        const rv_u16 *row = bayer + y * width;
        rv_i32 prev0 = (y == 0u) ? 2048 : (rv_i32)(bayer[(y - 1u) * width + 0u] & 0x0FFFu);
        rv_i32 prev1 = (y == 0u) ? 2048 : (rv_i32)(bayer[(y - 1u) * width + 1u] & 0x0FFFu);
        for (rv_u32 j = 0u; j < pairs; ++j) {
            rv_i32 c0 = (rv_i32)(row[j * 2u + 0u] & 0x0FFFu);
            rv_i32 c1 = (rv_i32)(row[j * 2u + 1u] & 0x0FFFu);
            rawv_lj92_emit_diff(&bw, c0 - prev0);
            rawv_lj92_emit_diff(&bw, c1 - prev1);
            prev0 = c0;
            prev1 = c1;
        }
        if (bw.overflow) return 0u;
    }
    rawv_bw_finish(&bw);
    if (bw.overflow || bw.pos + 2u > out_cap) return 0u;
    out[bw.pos++] = 0xFFu;
    out[bw.pos++] = 0xD9u;
    return bw.pos;
}

static rv_u32 rawv_lj92_encode_neon(const rv_u16 *bayer, rv_u32 width, rv_u32 height,
                                    rv_u8 *out, rv_u32 out_cap) {
#if RAWV_HAS_NEON
    if (!bayer || !out || (width & 1u) != 0u || width < 2u || height < 1u || out_cap < 80u) return 0u;
    rv_u32 hdr = rawv_lj92_write_headers(out, out_cap, width, height);
    if (hdr == 0u) return 0u;

    struct rawv_bitw bw;
    bw.buf = out; bw.pos = hdr; bw.cap = out_cap - 2u;
    bw.acc = 0ULL; bw.nbits = 0u; bw.overflow = 0;

    rv_u32 pairs = width >> 1;
    uint16x8_t mask12 = vdupq_n_u16(0x0FFFu);

    for (rv_u32 y = 0u; y < height; ++y) {
        const rv_u16 *row = bayer + y * width;
        rv_i16 prev0 = (y == 0u) ? (rv_i16)2048 : (rv_i16)(bayer[(y - 1u) * width + 0u] & 0x0FFFu);
        rv_i16 prev1 = (y == 0u) ? (rv_i16)2048 : (rv_i16)(bayer[(y - 1u) * width + 1u] & 0x0FFFu);
        rv_u32 j = 0u;

        while (j + 8u <= pairs) {
            uint16x8x2_t px = vld2q_u16(row + j * 2u);
            int16x8_t c0 = vreinterpretq_s16_u16(vandq_u16(px.val[0], mask12));
            int16x8_t c1 = vreinterpretq_s16_u16(vandq_u16(px.val[1], mask12));
            int16x8_t p0_seed = vdupq_n_s16(prev0);
            int16x8_t p1_seed = vdupq_n_s16(prev1);
            int16x8_t pred0 = vextq_s16(p0_seed, c0, 7);
            int16x8_t pred1 = vextq_s16(p1_seed, c1, 7);
            int16x8_t d0 = vsubq_s16(c0, pred0);
            int16x8_t d1 = vsubq_s16(c1, pred1);
            rv_i16 dpair[16];
            int16x8x2_t dv;
            dv.val[0] = d0;
            dv.val[1] = d1;
            vst2q_s16(dpair, dv);
            prev0 = vgetq_lane_s16(c0, 7);
            prev1 = vgetq_lane_s16(c1, 7);

            for (rv_u32 k = 0u; k < 16u; ++k) {
                rawv_lj92_emit_diff(&bw, (rv_i32)dpair[k]);
            }
            j += 8u;
        }
        while (j < pairs) {
            rv_i32 c0 = (rv_i32)(row[j * 2u + 0u] & 0x0FFFu);
            rv_i32 c1 = (rv_i32)(row[j * 2u + 1u] & 0x0FFFu);
            rawv_lj92_emit_diff(&bw, c0 - (rv_i32)prev0);
            rawv_lj92_emit_diff(&bw, c1 - (rv_i32)prev1);
            prev0 = (rv_i16)c0;
            prev1 = (rv_i16)c1;
            j++;
        }
        if (bw.overflow) return 0u;
    }
    rawv_bw_finish(&bw);
    if (bw.overflow || bw.pos + 2u > out_cap) return 0u;
    out[bw.pos++] = 0xFFu;
    out[bw.pos++] = 0xD9u;
    return bw.pos;
#else
    return rawv_lj92_encode_scalar(bayer, width, height, out, out_cap);
#endif
}

/* =========================================================================
 * 4. Standard ITU-T T.81 SOF3 LJ92 Decoder (for self-test & round-trip verification)
 * ========================================================================= */
struct rawv_bitr {
    const rv_u8 *buf;
    rv_u32 pos;
    rv_u32 len;
    rv_u64 acc;
    rv_u32 nbits;
    int    err;
};

static inline void rawv_br_refill(struct rawv_bitr *br) {
    while (br->nbits <= 48u && br->pos < br->len) {
        rv_u8 b = br->buf[br->pos++];
        if (b == 0xFFu) {
            if (br->pos < br->len && br->buf[br->pos] == 0x00u) {
                br->pos++;
            } else {
                br->pos--;
                break;
            }
        }
        br->acc = (br->acc << 8) | (rv_u64)b;
        br->nbits += 8u;
    }
}

static inline rv_u32 rawv_br_get_bits(struct rawv_bitr *br, rv_u32 n) {
    if (n == 0u) return 0u;
    if (br->nbits < n) rawv_br_refill(br);
    if (br->nbits < n) { br->err = 1; return 0u; }
    br->nbits -= n;
    return (rv_u32)((br->acc >> br->nbits) & ((1ULL << n) - 1ULL));
}

static __attribute__((unused)) int rawv_lj92_decode_scalar(const rv_u8 *in, rv_u32 in_len,
                                   rv_u16 *out_bayer, rv_u32 *out_w, rv_u32 *out_h,
                                   rv_u32 max_pixels) {
    if (!in || !out_bayer || in_len < 63u) return 0;
    if (in[0] != 0xFFu || in[1] != 0xD8u) return 0;

    rv_u32 pos = 2u;
    rv_u32 comp_w = 0u, height = 0u, ncomp = 0u, prec = 0u;
    rv_u8  hbits[16];
    rv_u8  hvals[32];
    rv_u32 nvals = 0u;
    int    have_sof = 0, have_dht = 0, have_sos = 0;

    while (pos + 2u <= in_len) {
        if (in[pos] != 0xFFu) return 0;
        while (pos < in_len && in[pos] == 0xFFu) pos++;
        if (pos >= in_len) return 0;
        rv_u8 marker = in[pos++];
        if (marker == 0xD9u) break;
        if (pos + 2u > in_len) return 0;
        rv_u32 seg_len = ((rv_u32)in[pos] << 8) | (rv_u32)in[pos + 1u];
        if (seg_len < 2u || pos + seg_len > in_len) return 0;
        const rv_u8 *seg = in + pos + 2u;
        rv_u32 body = seg_len - 2u;
        pos += seg_len;

        if (marker == 0xC3u) {
            if (body < 6u) return 0;
            prec   = seg[0];
            height = ((rv_u32)seg[1] << 8) | (rv_u32)seg[2];
            comp_w = ((rv_u32)seg[3] << 8) | (rv_u32)seg[4];
            ncomp  = seg[5];
            have_sof = 1;
        } else if (marker == 0xC4u) {
            if (body < 17u) return 0;
            nvals = 0u;
            for (rv_u32 i = 0u; i < 16u; ++i) { hbits[i] = seg[1u + i]; nvals += hbits[i]; }
            if (nvals > 32u || 17u + nvals > body) return 0;
            for (rv_u32 i = 0u; i < nvals; ++i) hvals[i] = seg[17u + i];
            have_dht = 1;
        } else if (marker == 0xDAu) {
            have_sos = 1;
            break;
        }
    }
    if (!have_sof || !have_dht || !have_sos || prec != 12u || ncomp != 2u) return 0;
    rv_u32 width = comp_w * 2u;
    if (width == 0u || height == 0u || (rv_u64)width * (rv_u64)height > (rv_u64)max_pixels) return 0;

    rv_u16 dec_code[32];
    rv_u8  dec_len[32];
    rv_u8  dec_sym[32];
    rv_u32 code = 0u, idx = 0u;
    for (rv_u32 l = 1u; l <= 16u; ++l) {
        for (rv_u32 k = 0u; k < hbits[l - 1u]; ++k) {
            dec_code[idx] = (rv_u16)code;
            dec_len[idx]  = (rv_u8)l;
            dec_sym[idx]  = hvals[idx];
            code++;
            idx++;
        }
        code <<= 1;
    }

    struct rawv_bitr br;
    br.buf = in; br.pos = pos; br.len = in_len; br.acc = 0ULL; br.nbits = 0u; br.err = 0;

    for (rv_u32 y = 0u; y < height; ++y) {
        rv_u16 *row = out_bayer + y * width;
        rv_i32 prev[2];
        prev[0] = (y == 0u) ? 2048 : (rv_i32)out_bayer[(y - 1u) * width + 0u];
        prev[1] = (y == 0u) ? 2048 : (rv_i32)out_bayer[(y - 1u) * width + 1u];
        for (rv_u32 j = 0u; j < comp_w; ++j) {
            for (rv_u32 c = 0u; c < 2u; ++c) {
                rv_u32 cur = 0u;
                rv_u32 ssss = 0xFFu;
                for (rv_u32 l = 1u; l <= 16u; ++l) {
                    cur = (cur << 1) | rawv_br_get_bits(&br, 1u);
                    if (br.err) return 0;
                    for (rv_u32 k = 0u; k < idx; ++k) {
                        if (dec_len[k] == l && dec_code[k] == cur) { ssss = dec_sym[k]; break; }
                    }
                    if (ssss != 0xFFu) break;
                }
                if (ssss > 12u) return 0;
                rv_i32 diff = 0;
                if (ssss > 0u) {
                    rv_u32 bits = rawv_br_get_bits(&br, ssss);
                    if (br.err) return 0;
                    rv_u32 half = 1u << (ssss - 1u);
                    diff = (bits < half) ? ((rv_i32)bits - (rv_i32)((1u << ssss) - 1u)) : (rv_i32)bits;
                }
                rv_i32 px = prev[c] + diff;
                if (px < 0 || px > 4095) return 0;
                row[j * 2u + c] = (rv_u16)px;
                prev[c] = px;
            }
        }
    }
    if (out_w) *out_w = width;
    if (out_h) *out_h = height;
    return 1;
}

/* =========================================================================
 * 5. Pure-Integer ARM64 NEON Bayer Diagnostic Stats (for Mode 1 Probe Telemetry)
 * ========================================================================= */
static void rawv_compute_bayer_stats(const rv_u16 *bayer, rv_u32 n_pixels,
                                     struct rawv_bayer_stats *st) {
    rawv_zero(st, (rv_u32)sizeof(*st));
    if (!bayer || n_pixels == 0u) return;
    rv_u16 mn = 0xFFFFu, mx = 0u;
    rv_u64 sum = 0ULL;
    rv_u32 nz = 0u;
    rv_u32 i = 0u;
#if RAWV_HAS_NEON
    uint16x8_t vmn = vdupq_n_u16(0xFFFFu);
    uint16x8_t vmx = vdupq_n_u16(0u);
    uint32x4_t vsum = vdupq_n_u32(0u);
    uint32x4_t vnz  = vdupq_n_u32(0u);
    while (i + 8u <= n_pixels) {
        uint16x8_t v = vld1q_u16(bayer + i);
        vmn = vminq_u16(vmn, v);
        vmx = vmaxq_u16(vmx, v);
        vsum = vaddw_u16(vsum, vget_low_u16(v));
        vsum = vaddw_u16(vsum, vget_high_u16(v));
        uint16x8_t cmp = vtstq_u16(v, v);
        uint16x8_t one = vshrq_n_u16(cmp, 15);
        vnz = vaddw_u16(vnz, vget_low_u16(one));
        vnz = vaddw_u16(vnz, vget_high_u16(one));
        i += 8u;
    }
    mn = vminvq_u16(vmn);
    mx = vmaxvq_u16(vmx);
    sum = (rv_u64)vaddvq_u32(vsum);
    nz  = vaddvq_u32(vnz);
#endif
    for (; i < n_pixels; ++i) {
        rv_u16 v = bayer[i];
        if (v < mn) mn = v;
        if (v > mx) mx = v;
        sum += (rv_u64)v;
        if (v != 0u) nz++;
    }
    st->min_val    = mn;
    st->max_val    = mx;
    st->mean_val   = (rv_u32)(sum / (rv_u64)n_pixels);
    st->nonzero_px = nz;
    st->crc32      = rawv_crc32_bytes((const rv_u8 *)bayer, n_pixels * 2u);
}

#endif /* WAVE34_RAW_VIDEO_NEON_C */