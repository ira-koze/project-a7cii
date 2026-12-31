/*
 * stills_fx_core.c — Wave 19 Unified High-Speed Baseline JPEG Codec &
 *                    33 MP Stills Film FX Engine (Cold Control / Parser / Pipeline, -Oz).
 *
 * Hot 6 inner loops (`sfx_idct_8x8`, `sfx_fdct_quant_8x8_zz`, `sfx_decode_block_impl`,
 * `sfx_encode_block_zz`, `sfx_dct_grain_strip`, `sfx_dexp_blend_mcu`) live in
 * `stills_fx_hot.c` and compile at `-O2 -fno-unroll-loops`.
 *
 * Wave 19 Improvements:
 *   - Eliminated ~5 KB duplicate single-threaded fallback (unified ring pipeline!)
 *   - Capped Grain AC active bins (24 Fine / 20 Classic+800T) -> halves size bloat
 *   - Preserves complete Sony input DHT tables when all Baseline symbols are present
 *   - Exact 768 B stack streaming box-filter 64x48 Y8 Onion-Skin Ghost (0 aliasing!)
 *   - Overflow-proof `sfx_enc_bytes_raw` (F-16)
 */
#include "stills_fx_core.h"
#ifdef __ARM_NEON
#include <arm_neon.h>
#endif

typedef sfx_u64 sfx_u64_a __attribute__((aligned(1), may_alias));
typedef sfx_u32 sfx_u32_a __attribute__((aligned(1), may_alias));

static inline void sfx_cpu_relax(void) {
#if defined(__aarch64__)
    __asm__ volatile("yield" ::: "memory");
#elif defined(__x86_64__) || defined(__i386__)
    __asm__ volatile("pause" ::: "memory");
#else
    __asm__ volatile("" ::: "memory");
#endif
}

__attribute__((noinline)) static void sfx_memset_u8(sfx_u8 *dst, sfx_u8 v, sfx_u32 n) {
    for (sfx_u32 i = 0u; i < n; i++) dst[i] = v;
}

static inline void sfx_memzero(void *dst, sfx_u32 n) {
    sfx_memset_u8((sfx_u8 *)dst, 0u, n);
}

__attribute__((noinline)) static void sfx_memcpy(void *dst, const void *src, sfx_u32 n) {
    sfx_u8 *d = (sfx_u8 *)dst;
    const sfx_u8 *s = (const sfx_u8 *)src;
    sfx_u32 i = 0u;
#ifdef __ARM_NEON
    for (; i + 16u <= n; i += 16u) vst1q_u8(d + i, vld1q_u8(s + i));
#endif
    for (; i < n; i++) d[i] = s[i];
}

static inline sfx_u8 sfx_clamp_u8(sfx_s32 v) {
    if (v < 0) return 0u;
    if (v > 255) return 255u;
    return (sfx_u8)v;
}

/* ITU-T.81 / ISO 10918-1 Figure A.6: zigzag index [0..63] -> natural 8x8 index */
static const sfx_u8 SFX_ZIGZAG[64] = {
     0,  1,  8, 16,  9,  2,  3, 10,
    17, 24, 32, 25, 18, 11,  4,  5,
    12, 19, 26, 33, 40, 48, 41, 34,
    27, 20, 13,  6,  7, 14, 21, 28,
    35, 42, 49, 56, 57, 50, 43, 36,
    29, 22, 15, 23, 30, 37, 44, 51,
    58, 59, 52, 45, 38, 31, 39, 46,
    53, 60, 61, 54, 47, 55, 62, 63
};

/* ISO/IEC 10918-1 Annex K.3 Complete Baseline Huffman Tables */
static const sfx_u8 SFX_STD_DC_LUMA_BITS[17] = {
    0, 0, 1, 5, 1, 1, 1, 1, 1, 1, 0, 0, 0, 0, 0, 0, 0
};
static const sfx_u8 SFX_STD_DC_LUMA_VAL[12] = {
    0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11
};
static const sfx_u8 SFX_STD_DC_CHROMA_BITS[17] = {
    0, 0, 3, 1, 1, 1, 1, 1, 1, 1, 1, 1, 0, 0, 0, 0, 0
};
static const sfx_u8 SFX_STD_AC_LUMA_BITS[17] = {
    0, 0, 2, 1, 3, 3, 2, 4, 3, 5, 5, 4, 4, 0, 0, 1, 0x7d
};
static const sfx_u8 SFX_STD_AC_LUMA_VAL[162] = {
    0x01, 0x02, 0x03, 0x00, 0x04, 0x11, 0x05, 0x12,
    0x21, 0x31, 0x41, 0x06, 0x13, 0x51, 0x61, 0x07,
    0x22, 0x71, 0x14, 0x32, 0x81, 0x91, 0xa1, 0x08,
    0x23, 0x42, 0xb1, 0xc1, 0x15, 0x52, 0xd1, 0xf0,
    0x24, 0x33, 0x62, 0x72, 0x82, 0x09, 0x0a, 0x16,
    0x17, 0x18, 0x19, 0x1a, 0x25, 0x26, 0x27, 0x28,
    0x29, 0x2a, 0x34, 0x35, 0x36, 0x37, 0x38, 0x39,
    0x3a, 0x43, 0x44, 0x45, 0x46, 0x47, 0x48, 0x49,
    0x4a, 0x53, 0x54, 0x55, 0x56, 0x57, 0x58, 0x59,
    0x5a, 0x63, 0x64, 0x65, 0x66, 0x67, 0x68, 0x69,
    0x6a, 0x73, 0x74, 0x75, 0x76, 0x77, 0x78, 0x79,
    0x7a, 0x83, 0x84, 0x85, 0x86, 0x87, 0x88, 0x89,
    0x8a, 0x92, 0x93, 0x94, 0x95, 0x96, 0x97, 0x98,
    0x99, 0x9a, 0xa2, 0xa3, 0xa4, 0xa5, 0xa6, 0xa7,
    0xa8, 0xa9, 0xaa, 0xb2, 0xb3, 0xb4, 0xb5, 0xb6,
    0xb7, 0xb8, 0xb9, 0xba, 0xc2, 0xc3, 0xc4, 0xc5,
    0xc6, 0xc7, 0xc8, 0xc9, 0xca, 0xd2, 0xd3, 0xd4,
    0xd5, 0xd6, 0xd7, 0xd8, 0xd9, 0xda, 0xe1, 0xe2,
    0xe3, 0xe4, 0xe5, 0xe6, 0xe7, 0xe8, 0xe9, 0xea,
    0xf1, 0xf2, 0xf3, 0xf4, 0xf5, 0xf6, 0xf7, 0xf8,
    0xf9, 0xfa
};
static const sfx_u8 SFX_STD_AC_CHROMA_BITS[17] = {
    0, 0, 2, 1, 2, 4, 4, 3, 4, 7, 5, 4, 4, 0, 1, 2, 0x77
};
static const sfx_u8 SFX_STD_AC_CHROMA_VAL[162] = {
    0x00, 0x01, 0x02, 0x03, 0x11, 0x04, 0x05, 0x21,
    0x31, 0x06, 0x12, 0x41, 0x51, 0x07, 0x61, 0x71,
    0x13, 0x22, 0x32, 0x81, 0x08, 0x14, 0x42, 0x91,
    0xa1, 0xb1, 0xc1, 0x09, 0x23, 0x33, 0x52, 0xf0,
    0x15, 0x62, 0x72, 0xd1, 0x0a, 0x16, 0x24, 0x34,
    0xe1, 0x25, 0xf1, 0x17, 0x18, 0x19, 0x1a, 0x26,
    0x27, 0x28, 0x29, 0x2a, 0x35, 0x36, 0x37, 0x38,
    0x39, 0x3a, 0x43, 0x44, 0x45, 0x46, 0x47, 0x48,
    0x49, 0x4a, 0x53, 0x54, 0x55, 0x56, 0x57, 0x58,
    0x59, 0x5a, 0x63, 0x64, 0x65, 0x66, 0x67, 0x68,
    0x69, 0x6a, 0x73, 0x74, 0x75, 0x76, 0x77, 0x78,
    0x79, 0x7a, 0x82, 0x83, 0x84, 0x85, 0x86, 0x87,
    0x88, 0x89, 0x8a, 0x92, 0x93, 0x94, 0x95, 0x96,
    0x97, 0x98, 0x99, 0x9a, 0xa2, 0xa3, 0xa4, 0xa5,
    0xa6, 0xa7, 0xa8, 0xa9, 0xaa, 0xb2, 0xb3, 0xb4,
    0xb5, 0xb6, 0xb7, 0xb8, 0xb9, 0xba, 0xc2, 0xc3,
    0xc4, 0xc5, 0xc6, 0xc7, 0xc8, 0xc9, 0xca, 0xd2,
    0xd3, 0xd4, 0xd5, 0xd6, 0xd7, 0xd8, 0xd9, 0xda,
    0xe2, 0xe3, 0xe4, 0xe5, 0xe6, 0xe7, 0xe8, 0xe9,
    0xea, 0xf2, 0xf3, 0xf4, 0xf5, 0xf6, 0xf7, 0xf8,
    0xf9, 0xfa
};

/* =========================================================================
 * Baseline JPEG Header Parser & Cold Bitstream Slow Paths
 * ========================================================================= */

static sfx_err_t sfx_build_huff_dec(struct sfx_huff_dec *hd, int is_ac) {
    sfx_u16 huffcode[256];
    sfx_u8  huffsize[256];
    sfx_u32 k = 0u;

    for (sfx_u32 l = 1u; l <= 16u; l++) {
        sfx_u32 cnt = hd->bits[l];
        if (k + cnt > 256u) return SFX_ERR_BAD_DHT;
        for (sfx_u32 i = 0u; i < cnt; i++) huffsize[k++] = (sfx_u8)l;
    }
    sfx_u32 total = k;

    sfx_u32 code = 0u, si = 1u;
    k = 0u;
    while (k < total) {
        while (k < total && huffsize[k] == si) {
            if (code >= (1u << si)) return SFX_ERR_BAD_DHT;
            huffcode[k++] = (sfx_u16)code++;
        }
        code <<= 1;
        si++;
        if (si > 17u) break;
    }

    sfx_u32 p = 0u;
    for (sfx_u32 l = 1u; l <= 16u; l++) {
        if (hd->bits[l]) {
            hd->valoffset[l] = (sfx_s32)p - (sfx_s32)huffcode[p];
            p += hd->bits[l];
            hd->maxcode[l] = (sfx_s32)huffcode[p - 1u];
        } else {
            hd->maxcode[l] = -1;
            hd->valoffset[l] = 0;
        }
    }
    hd->maxcode[17] = 0x7fffffff;

    sfx_memzero(hd->look_sym, (sfx_u32)sizeof(hd->look_sym));
    if (is_ac) sfx_memzero(hd->look_ac, (sfx_u32)sizeof(hd->look_ac));

    p = 0u;
    for (sfx_u32 l = 1u; l <= 10u; l++) {
        for (sfx_u32 i = 0u; i < hd->bits[l]; i++, p++) {
            sfx_u32 shift = 10u - l;
            sfx_u32 base = (sfx_u32)huffcode[p] << shift;
            sfx_u32 span = 1u << shift;
            sfx_u8  sym  = hd->huffval[p];
            sfx_u16 entry = (sfx_u16)((l << 8) | sym);
            for (sfx_u32 j = 0u; j < span; j++) hd->look_sym[base + j] = entry;
            if (is_ac) {
                sfx_u32 run = sym >> 4;
                sfx_u32 sz  = sym & 0x0Fu;
                if (sym == 0x00u) {
                    sfx_s32 eob_e = (sfx_s32)(l << 8);
                    for (sfx_u32 j = 0u; j < span; j++) hd->look_ac[base + j] = eob_e;
                } else if (sz > 0u && sz <= 10u && l + sz <= 10u) {
                    sfx_u32 tot = l + sz, rem = 10u - tot;
                    sfx_s32 vt  = 1 << (sz - 1u);
                    sfx_s32 neg_add = (sfx_s32)(~0u << sz) + 1;
                    sfx_u32 meta = (run << 4) | tot;
                    for (sfx_u32 j = 0u; j < span; j++) {
                        sfx_u32 extra = (j >> rem) & ((1u << sz) - 1u);
                        sfx_s32 acv = (sfx_s32)extra + (((sfx_s32)extra < vt) ? neg_add : 0);
                        hd->look_ac[base + j] = (sfx_s32)(((sfx_u32)(sfx_u16)(sfx_s16)acv << 16) | meta);
                    }
                }
            }
        }
    }
    hd->present = 1u;
    return SFX_OK;
}

static void sfx_build_huff_enc(struct sfx_huff_enc *he,
                               const sfx_u8 bits[17], const sfx_u8 *vals) {
    sfx_memzero(he, (sfx_u32)sizeof(*he));
    sfx_u32 code = 0u, p = 0u;
    for (sfx_u32 l = 1u; l <= 16u; l++) {
        for (sfx_u32 i = 0u; i < bits[l]; i++, p++) {
            sfx_u8 sym = vals[p];
            he->code[sym] = (sfx_u16)code++;
            he->size[sym] = (sfx_u8)l;
        }
        code <<= 1;
    }
}

/* Wave 19: Validate whether an input DHT contains all Baseline DC (12) or AC (162) symbols
 * so we can reuse Sony's BIONZ XR custom Huffman tables cleanly when complete! */
static sfx_u32 sfx_dht_complete_nvals(const struct sfx_huff_dec *hd, int is_ac) {
    if (!hd || !hd->present) return 0u;
    sfx_u32 total = 0u;
    for (sfx_u32 l = 1u; l <= 16u; l++) total += hd->bits[l];
    if (total == 0u || total > 256u) return 0u;

    if (!is_ac) {
        sfx_u32 mask = 0u;
        for (sfx_u32 i = 0u; i < total; i++) {
            sfx_u8 sym = hd->huffval[i];
            if (sym < 12u) mask |= (1u << sym);
        }
        return (mask == 0x0FFFu) ? total : 0u;
    }
    sfx_u8 seen[256];
    sfx_memzero(seen, 256u);
    for (sfx_u32 i = 0u; i < total; i++) seen[hd->huffval[i]] = 1u;
    if (!seen[0x00u] || !seen[0xF0u]) return 0u;
    for (sfx_u32 r = 0u; r < 16u; r++) {
        for (sfx_u32 s = 1u; s <= 10u; s++) {
            if (!seen[(r << 4) | s]) return 0u;
        }
    }
    return total;
}

static int sfx_match_jpeg_head(const sfx_u8 *p, sfx_u32 avail, sfx_u8 *out_had_soi) {
    if (avail >= 4u && p[0] == 0xFFu && p[1] == 0xD8u && p[2] == 0xFFu) {
        *out_had_soi = 1u;
        return 1;
    }
    if (avail >= 70u && p[0] == 0xFFu && p[1] == 0xDBu) {
        sfx_u32 dqt_len = ((sfx_u32)p[2] << 8) | (sfx_u32)p[3];
        if (dqt_len >= 67u && dqt_len <= 522u && 2u + dqt_len < avail && p[2u + dqt_len] == 0xFFu) {
            *out_had_soi = 0u;
            return 1;
        }
    }
    return 0;
}

static int sfx_find_soi(const sfx_u8 *src, sfx_u32 len, sfx_u32 *out_off, sfx_u8 *out_had_soi) {
    if (len < 4u) return 0;
    if (sfx_match_jpeg_head(src, len, out_had_soi)) { *out_off = 0u; return 1; }
    if (len > SFX_SCN_PREFIX_LEN + 4u &&
        sfx_match_jpeg_head(src + SFX_SCN_PREFIX_LEN, len - SFX_SCN_PREFIX_LEN, out_had_soi)) {
        *out_off = SFX_SCN_PREFIX_LEN;
        return 1;
    }
    sfx_u32 lim = (len - 3u < 256u) ? (len - 3u) : 256u;
    for (sfx_u32 i = 1u; i < lim; i++) {
        if (i == SFX_SCN_PREFIX_LEN) continue;
        if (sfx_match_jpeg_head(src + i, len - i, out_had_soi)) { *out_off = i; return 1; }
    }
    return 0;
}

static sfx_err_t sfx_parse_jpeg(struct sfx_jpeg_dec *d, const sfx_u8 *src, sfx_u32 len,
                                int header_only) {
    sfx_memzero(d, (sfx_u32)sizeof(*d));
    if (!src || len < 16u) return SFX_ERR_BAD_ARG;

    sfx_u32 soi = 0u;
    sfx_u8 had_soi = 0u;
    if (!sfx_find_soi(src, len, &soi, &had_soi)) return SFX_ERR_NO_SOI;

    d->data = src; d->len = len; d->soi_off = soi; d->had_soi = had_soi;
    sfx_u32 pos = soi + (had_soi ? 2u : 0u);
    int got_sof = 0;

    while (pos + 2u <= len) {
        if (src[pos] != 0xFFu) return SFX_ERR_NO_SOI;
        while (pos < len && src[pos] == 0xFFu) pos++;
        if (pos >= len) return SFX_ERR_TRUNCATED;
        sfx_u8 marker = src[pos++];

        if (marker == 0xD8u || marker == 0x01u) continue;
        if (marker == 0xD9u) return SFX_ERR_TRUNCATED;

        if (pos + 2u > len) return SFX_ERR_TRUNCATED;
        sfx_u32 seg_len = ((sfx_u32)src[pos] << 8) | (sfx_u32)src[pos + 1u];
        if (seg_len < 2u || pos + seg_len > len) return SFX_ERR_TRUNCATED;
        const sfx_u8 *seg = src + pos + 2u;
        sfx_u32 pay_len = seg_len - 2u;

        if ((marker >= 0xE0u && marker <= 0xEFu) || marker == 0xFEu) {
            if (d->n_meta < SFX_MAX_META_SEGS) {
                d->meta_off[d->n_meta] = pos - 2u;
                d->meta_len[d->n_meta] = seg_len + 2u;
                d->n_meta++;
            }
        } else if (marker == 0xDBu) {
            sfx_u32 o = 0u;
            while (o < pay_len) {
                sfx_u8 info = seg[o++];
                sfx_u8 pq = info >> 4, tq = info & 0x0Fu;
                if (pq != 0u || tq > 3u || o + 64u > pay_len) return SFX_ERR_BAD_DQT;
                for (sfx_u32 z = 0u; z < 64u; z++) {
                    sfx_u8 qv = seg[o + z];
                    if (qv == 0u) return SFX_ERR_BAD_DQT;
                    d->qt[tq][SFX_ZIGZAG[z]] = (sfx_u16)qv;
                }
                d->qt_valid[tq] = 1u;
                o += 64u;
            }
        } else if (marker == 0xC0u) {
            if (pay_len < 6u) return SFX_ERR_UNSUP_SOF;
            sfx_u8 prec = seg[0];
            sfx_u16 h = (sfx_u16)(((sfx_u32)seg[1] << 8) | seg[2]);
            sfx_u16 w = (sfx_u16)(((sfx_u32)seg[3] << 8) | seg[4]);
            sfx_u8 nc = seg[5];
            if (prec != 8u || (nc != 1u && nc != 3u) || w == 0u || h == 0u) return SFX_ERR_UNSUP_SOF;
            if (w > SFX_MAX_WIDTH || h > SFX_MAX_HEIGHT) return SFX_ERR_DIM_TOO_LARGE;
            if (pay_len != 6u + 3u * (sfx_u32)nc) return SFX_ERR_UNSUP_SOF;

            d->width = w; d->height = h; d->ncomp = nc;
            sfx_u8 hmax = 1u, vmax = 1u;
            for (sfx_u32 c = 0u; c < nc; c++) {
                d->comp[c].id = seg[6u + 3u * c];
                sfx_u8 hv = seg[7u + 3u * c], hs = hv >> 4, vs = hv & 0x0Fu, tq = seg[8u + 3u * c];
                if (hs < 1u || hs > 2u || vs < 1u || vs > 2u || tq > 3u) return SFX_ERR_UNSUP_SOF;
                if (c > 0u && (hs != 1u || vs != 1u)) return SFX_ERR_UNSUP_SOF;
                d->comp[c].h_samp = hs; d->comp[c].v_samp = vs; d->comp[c].qt_id = tq;
                if (hs > hmax) hmax = hs;
                if (vs > vmax) vmax = vs;
            }
            if (nc == 1u) { hmax = 1u; vmax = 1u; }
            d->h_max = hmax; d->v_max = vmax;
            d->mcu_w = (sfx_u16)(hmax * 8u); d->mcu_h = (sfx_u16)(vmax * 8u);
            d->mcus_x = ((sfx_u32)w + d->mcu_w - 1u) / d->mcu_w;
            d->mcus_y = ((sfx_u32)h + d->mcu_h - 1u) / d->mcu_h;
            got_sof = 1;
            if (header_only) return SFX_OK;
        } else if ((marker >= 0xC1u && marker <= 0xCFu) &&
                   marker != 0xC4u && marker != 0xC8u && marker != 0xCCu) {
            return SFX_ERR_UNSUP_SOF;
        } else if (marker == 0xC4u) {
            if (!header_only) {
                sfx_u32 o = 0u;
                while (o < pay_len) {
                    if (o + 17u > pay_len) return SFX_ERR_BAD_DHT;
                    sfx_u8 info = seg[o++];
                    sfx_u8 tc = info >> 4, th = info & 0x0Fu;
                    if (tc > 1u || th > 3u) return SFX_ERR_BAD_DHT;
                    struct sfx_huff_dec *hd = (tc == 0u) ? &d->dc_huff[th] : &d->ac_huff[th];
                    sfx_memzero(hd, (sfx_u32)sizeof(*hd));
                    sfx_u32 sum = 0u;
                    for (sfx_u32 l = 1u; l <= 16u; l++) { hd->bits[l] = seg[o++]; sum += hd->bits[l]; }
                    if (sum > 256u || o + sum > pay_len) return SFX_ERR_BAD_DHT;
                    for (sfx_u32 i = 0u; i < sum; i++) hd->huffval[i] = seg[o + i];
                    o += sum;
                    sfx_err_t er = sfx_build_huff_dec(hd, tc == 1u);
                    if (er != SFX_OK) return er;
                }
            }
        } else if (marker == 0xDDu) {
            if (pay_len != 2u) return SFX_ERR_TRUNCATED;
            d->restart_interval = (sfx_u16)(((sfx_u32)seg[0] << 8) | seg[1]);
        } else if (marker == 0xDAu) {
            if (!got_sof || pay_len < 1u + 2u * (sfx_u32)d->ncomp + 3u) return SFX_ERR_UNSUP_SOF;
            sfx_u8 ns = seg[0];
            if (ns != d->ncomp) return SFX_ERR_UNSUP_SOF;
            for (sfx_u32 j = 0u; j < ns; j++) {
                sfx_u8 cid = seg[1u + 2u * j], tdta = seg[2u + 2u * j];
                sfx_u8 td = tdta >> 4, ta = tdta & 0x0Fu;
                if (td > 3u || ta > 3u) return SFX_ERR_BAD_DHT;
                int matched = 0;
                for (sfx_u32 c = 0u; c < d->ncomp; c++) {
                    if (d->comp[c].id == cid) {
                        d->comp[c].dc_tbl = td; d->comp[c].ac_tbl = ta;
                        matched = 1; break;
                    }
                }
                if (!matched) return SFX_ERR_UNSUP_SOF;
            }
            for (sfx_u32 c = 0u; c < d->ncomp; c++) {
                if (!d->qt_valid[d->comp[c].qt_id]) return SFX_ERR_BAD_DQT;
                if (!d->dc_huff[d->comp[c].dc_tbl].present || !d->ac_huff[d->comp[c].ac_tbl].present)
                    return SFX_ERR_BAD_DHT;
            }
            d->scan_off = pos + seg_len;
            d->byte_pos = d->scan_off;
            d->bit_buf = 0ULL; d->bit_cnt = 0u;
            d->dc_pred[0] = d->dc_pred[1] = d->dc_pred[2] = 0;
            d->mcu_since_rst = 0u; d->next_rst_idx = 0u; d->hit_marker = 0u;
            return SFX_OK;
        }
        pos += seg_len;
    }
    return SFX_ERR_TRUNCATED;
}

sfx_err_t sfx_jpeg_probe(const sfx_u8 *src, sfx_u32 src_len,
                         sfx_u16 *out_w, sfx_u16 *out_h, sfx_u32 *out_soi_off) {
    struct sfx_jpeg_dec tmp;
    sfx_err_t er = sfx_parse_jpeg(&tmp, src, src_len, 1);
    if (er != SFX_OK) return er;
    if (out_w) *out_w = tmp.width;
    if (out_h) *out_h = tmp.height;
    if (out_soi_off) *out_soi_off = tmp.soi_off;
    return SFX_OK;
}

/* Cold slow paths invoked by stills_fx_hot.c */
__attribute__((noinline)) void sfx_dec_refill_slow(
    sfx_u64 *p_bbuf, sfx_u32 *p_bcnt, sfx_u32 *p_bpos, sfx_u8 *p_hit,
    const sfx_u8 *data, sfx_u32 dlen)
{
    sfx_u64 bbuf = *p_bbuf;
    sfx_u32 bcnt = *p_bcnt;
    sfx_u32 bpos = *p_bpos;
    sfx_u8  hit  = *p_hit;

    while (bcnt <= 56u && !hit) {
        if (bpos >= dlen) { hit = 0xD9u; break; }
        sfx_u8 b = data[bpos++];
        if (b == 0xFFu) {
            sfx_u32 ffp = bpos - 1u;
            while (bpos < dlen && data[bpos] == 0xFFu) bpos++;
            if (bpos >= dlen) { hit = 0xD9u; break; }
            sfx_u8 m = data[bpos];
            if (m == 0x00u) bpos++;
            else { bpos = ffp; hit = m; break; }
        }
        bbuf |= (sfx_u64)b << (56u - bcnt);
        bcnt += 8u;
    }
    *p_bbuf = bbuf; *p_bcnt = bcnt; *p_bpos = bpos; *p_hit = hit;
}

__attribute__((noinline)) int sfx_huff_decode_slow(
    sfx_u64 *p_bbuf, sfx_u32 *p_bcnt, sfx_u32 *p_bpos, sfx_u8 *p_hit,
    const sfx_u8 *data, sfx_u32 dlen, const struct sfx_huff_dec *hd)
{
    sfx_u64 bbuf = *p_bbuf;
    sfx_u32 bcnt = *p_bcnt;
    sfx_u32 bpos = *p_bpos;
    sfx_u8  hit  = *p_hit;
    sfx_s32 code = 0;

    for (sfx_u32 l = 1u; l <= 16u; l++) {
        if (bcnt == 0u) {
            if (!hit) sfx_dec_refill_slow(&bbuf, &bcnt, &bpos, &hit, data, dlen);
            if (bcnt == 0u) {
                *p_bbuf = bbuf; *p_bcnt = bcnt; *p_bpos = bpos; *p_hit = hit;
                return -1;
            }
        }
        sfx_s32 bit = (sfx_s32)(bbuf >> 63);
        bbuf <<= 1; bcnt--;
        code = (code << 1) | bit;
        if (code <= hd->maxcode[l]) {
            *p_bbuf = bbuf; *p_bcnt = bcnt; *p_bpos = bpos; *p_hit = hit;
            sfx_s32 idx = code + hd->valoffset[l];
            if (idx < 0 || idx >= 256) return -1;
            return (int)hd->huffval[idx];
        }
    }
    *p_bbuf = bbuf; *p_bcnt = bcnt; *p_bpos = bpos; *p_hit = hit;
    return -1;
}

static void sfx_consume_restart(struct sfx_jpeg_dec *d) {
    d->bit_buf = 0ULL; d->bit_cnt = 0u; d->hit_marker = 0u;
    while (d->byte_pos + 1u < d->len && d->data[d->byte_pos] != 0xFFu) d->byte_pos++;
    while (d->byte_pos < d->len && d->data[d->byte_pos] == 0xFFu) d->byte_pos++;
    if (d->byte_pos < d->len) {
        sfx_u8 m = d->data[d->byte_pos];
        if (m >= 0xD0u && m <= 0xD7u) d->byte_pos++;
    }
    d->dc_pred[0] = d->dc_pred[1] = d->dc_pred[2] = 0;
    d->mcu_since_rst = 0u;
    d->next_rst_idx = (sfx_u8)((d->next_rst_idx + 1u) & 7u);
}

static inline int sfx_decode_block(struct sfx_jpeg_dec *d, sfx_u32 comp_idx, sfx_s16 coef[64]) {
    return sfx_decode_block_impl(d, comp_idx, coef, (sfx_u64 *)0);
}
static inline int sfx_decode_block_zz(struct sfx_jpeg_dec *d, sfx_u32 comp_idx,
                                      sfx_s16 zz[64], sfx_u64 *nz_out) {
    return sfx_decode_block_impl(d, comp_idx, zz, nz_out);
}

/* =========================================================================
 * JPEG Header Writer & Overflow-Proof Byte Helpers (F-16)
 * ========================================================================= */

__attribute__((noinline)) static void sfx_enc_byte_raw(struct sfx_jpeg_enc *e, sfx_u8 b) {
    if (e->pos < e->cap) e->out[e->pos++] = b;
    else e->overflow = 1u;
}

/* F-16: Overflow-proof bounds check (handles arbitrary n without u32 wraparound) */
__attribute__((noinline)) static void sfx_enc_bytes_raw(struct sfx_jpeg_enc *e, const sfx_u8 *p, sfx_u32 n) {
    if (n <= e->cap && e->pos <= e->cap - n) {
        sfx_memcpy(e->out + e->pos, p, n);
        e->pos += n;
    } else {
        e->overflow = 1u;
    }
}

__attribute__((noinline)) static void sfx_enc_be16(struct sfx_jpeg_enc *e, sfx_u16 v) {
    sfx_enc_byte_raw(e, (sfx_u8)(v >> 8));
    sfx_enc_byte_raw(e, (sfx_u8)(v & 0xFFu));
}

static void sfx_enc_flush_bits(struct sfx_jpeg_enc *e) {
    while (e->bit_cnt >= 8u) {
        e->bit_cnt -= 8u;
        sfx_u8 b = (sfx_u8)((e->bit_buf >> e->bit_cnt) & 0xFFULL);
        sfx_enc_byte_raw(e, b);
        if (b == 0xFFu) sfx_enc_byte_raw(e, 0x00u);
    }
    if (e->bit_cnt > 0u) {
        sfx_u32 pad = 8u - e->bit_cnt;
        sfx_u8 b = (sfx_u8)(((e->bit_buf << pad) | ((1ULL << pad) - 1ULL)) & 0xFFULL);
        sfx_enc_byte_raw(e, b);
        if (b == 0xFFu) sfx_enc_byte_raw(e, 0x00u);
    }
    e->bit_buf = 0ULL; e->bit_cnt = 0u;
}

static inline void sfx_enc_emit_rst(struct sfx_jpeg_enc *e) {
    sfx_enc_flush_bits(e);
    sfx_enc_byte_raw(e, 0xFFu);
    sfx_enc_byte_raw(e, (sfx_u8)(0xD0u + e->next_rst_idx));
    e->next_rst_idx = (sfx_u8)((e->next_rst_idx + 1u) & 7u);
    e->dc_pred[0] = e->dc_pred[1] = e->dc_pred[2] = 0;
    e->mcu_since_rst = 0u;
}

__attribute__((noinline)) void sfx_enc_flush32_slow(
    struct sfx_jpeg_enc *e, sfx_u32 *p_pos, sfx_u32 w)
{
    sfx_u32 pos = *p_pos, cap = e->cap;
    sfx_u8 *out = e->out;
    for (int sh = 24; sh >= 0; sh -= 8) {
        sfx_u8 b = (sfx_u8)((w >> sh) & 0xFFu);
        if (pos < cap) out[pos++] = b; else e->overflow = 1u;
        if (b == 0xFFu) {
            if (pos < cap) out[pos++] = 0x00u; else e->overflow = 1u;
        }
    }
    *p_pos = pos;
}

static void sfx_emit_dht_seg(struct sfx_jpeg_enc *e, sfx_u8 tc_th,
                             const sfx_u8 bits[17], const sfx_u8 *vals, sfx_u32 nvals) {
    sfx_enc_be16(e, 0xFFC4u);
    sfx_enc_be16(e, (sfx_u16)(2u + 1u + 16u + nvals));
    sfx_enc_byte_raw(e, tc_th);
    sfx_enc_bytes_raw(e, &bits[1], 16u);
    sfx_enc_bytes_raw(e, vals, nvals);
}

sfx_u16 sfx_anam_desq_height(sfx_u16 src_h, sfx_u8 dsq_state) {
    if (dsq_state < 1u || dsq_state > 5u || src_h <= 16u) return src_h;
    static const sfx_u8 k_rn[5] = { 3u, 2u, 5u, 5u, 1u };
    static const sfx_u8 k_rd[5] = { 4u, 3u, 8u, 9u, 2u };
    sfx_u32 rn = k_rn[dsq_state - 1u], rd = k_rd[dsq_state - 1u];
    sfx_u32 h = (((sfx_u32)src_h * rn + (rd >> 1)) / rd) & ~15u;
    if (h < 16u) h = 16u;
    if (h > (sfx_u32)src_h) h = (sfx_u32)src_h;
    return (sfx_u16)h;
}

__attribute__((noinline)) static sfx_u32 sfx_exif_rd(const sfx_u8 *p, int le, sfx_u32 n) {
    sfx_u32 v = 0u;
    for (sfx_u32 i = 0u; i < n; i++) v |= (sfx_u32)p[le ? i : (n - 1u - i)] << (8u * i);
    return v;
}

__attribute__((noinline)) void sfx_patch_exif_height(sfx_u8 *buf, sfx_u32 len, sfx_u16 old_h, sfx_u16 new_h) {
    if (!buf || len < 22u || old_h == new_h) return;
    sfx_u32 pos = (sfx_exif_rd(buf, 0, 2u) == 0xFFD8u) ? 2u : 0u;
    while (pos + 4u <= len && buf[pos] == 0xFFu) {
        sfx_u8 m = buf[pos + 1u];
        if (m == 0xDAu || m == 0xD9u || m == 0xC0u || m == 0xDBu) break;
        sfx_u32 slen = sfx_exif_rd(buf + pos + 2u, 0, 2u);
        if (slen < 2u || pos + 2u + slen > len) break;
        if (m == 0xE1u && slen >= 16u && sfx_exif_rd(buf + pos + 4u, 0, 4u) == 0x45786966u &&
            sfx_exif_rd(buf + pos + 8u, 0, 2u) == 0u) {
            sfx_u8 *tiff = buf + pos + 10u;
            sfx_u32 hdr = sfx_exif_rd(tiff, 0, 4u), tlen = slen - 8u;
            int le = (hdr == 0x49492A00u) ? 1 : (hdr == 0x4D4D002Au) ? 0 : -1;
            if (le >= 0) {
                sfx_u32 offs[2] = { sfx_exif_rd(tiff + 4u, le, 4u), 0u };
                for (sfx_u32 pass = 0u; pass < 2u; pass++) {
                    sfx_u32 off = offs[pass], want = pass ? 0xA003u : 0x0101u;
                    if ((pass && !off) || off + 2u > tlen) continue;
                    sfx_u32 cnt = sfx_exif_rd(tiff + off, le, 2u);
                    for (sfx_u32 i = 0u, eo = off + 2u; i < cnt && eo + 12u <= tlen; i++, eo += 12u) {
                        sfx_u32 tag = sfx_exif_rd(tiff + eo, le, 2u), typ = sfx_exif_rd(tiff + eo + 2u, le, 2u);
                        if (sfx_exif_rd(tiff + eo + 4u, le, 4u) != 1u) continue;
                        if (tag == 0x8769u && typ == 4u && !pass) offs[1] = sfx_exif_rd(tiff + eo + 8u, le, 4u);
                        else if (tag == want && (typ == 3u || typ == 4u)) {
                            sfx_u32 sz = (typ == 3u) ? 2u : 4u;
                            if (sfx_exif_rd(tiff + eo + 8u, le, sz) == (sfx_u32)old_h) {
                                for (sfx_u32 k = 0u; k < sz; k++)
                                    tiff[eo + 8u + (le ? k : (sz - 1u - k))] = (sfx_u8)((sfx_u32)new_h >> (8u * k));
                            }
                        }
                    }
                }
            }
        }
        pos += 2u + slen;
    }
}

__attribute__((noinline)) static void sfx_enc_init_header(struct sfx_jpeg_enc *e, const struct sfx_jpeg_dec *d,
                                sfx_u16 out_h, sfx_u8 *dst, sfx_u32 dst_cap, sfx_u32 q_scale_pct) {
    sfx_memzero(e, (sfx_u32)sizeof(*e));
    e->out = dst;
    e->cap = dst_cap;

    if (d->soi_off > 0u) sfx_enc_bytes_raw(e, d->data, d->soi_off);
    if (d->had_soi) sfx_enc_be16(e, 0xFFD8u);
    for (sfx_u32 i = 0u; i < d->n_meta; i++) {
        sfx_u32 mpos = e->pos;
        sfx_enc_bytes_raw(e, d->data + d->meta_off[i], d->meta_len[i]);
        if (out_h != d->height && !e->overflow) sfx_patch_exif_height(e->out + mpos, d->meta_len[i], d->height, out_h);
    }

    const sfx_u16 *src_q0 = d->qt[d->comp[0].qt_id];
    const sfx_u16 *src_q1 = (d->ncomp > 1u) ? d->qt[d->comp[1].qt_id] : src_q0;
    sfx_u32 nqt = (d->ncomp > 1u) ? 2u : 1u;

    for (sfx_u32 t = 0u; t < nqt; t++) {
        const sfx_u16 *sq = (t == 0u) ? src_q0 : src_q1;
        for (sfx_u32 i = 0u; i < 64u; i++) {
            sfx_u32 qv = ((sfx_u32)sq[i] * q_scale_pct + 50u) / 100u;
            if (qv < 1u) qv = 1u;
            if (qv > 255u) qv = 255u;
            e->qt_enc[t][i] = (sfx_u16)qv;
            e->qt_recip[t][i] = ((1u << 20) + (qv - 1u)) / qv;
        }
        sfx_enc_be16(e, 0xFFDBu);
        sfx_enc_be16(e, 67u);
        sfx_enc_byte_raw(e, (sfx_u8)t);
        for (sfx_u32 z = 0u; z < 64u; z++) {
            sfx_enc_byte_raw(e, (sfx_u8)e->qt_enc[t][SFX_ZIGZAG[z]]);
        }
    }

    sfx_enc_be16(e, 0xFFC0u);
    sfx_enc_be16(e, (sfx_u16)(8u + 3u * (sfx_u32)d->ncomp));
    sfx_enc_byte_raw(e, 8u);
    sfx_enc_be16(e, out_h);
    sfx_enc_be16(e, d->width);
    sfx_enc_byte_raw(e, d->ncomp);
    for (sfx_u32 c = 0u; c < d->ncomp; c++) {
        sfx_enc_byte_raw(e, d->comp[c].id);
        sfx_enc_byte_raw(e, (sfx_u8)((d->comp[c].h_samp << 4) | d->comp[c].v_samp));
        sfx_enc_byte_raw(e, (sfx_u8)((c == 0u) ? 0u : 1u));
    }

    /* Wave 19: Reuse Sony's input DHT when complete, else ISO Annex K.3 baseline tables! */
    for (sfx_u32 c = 0u; c < ((d->ncomp > 1u) ? 2u : 1u); c++) {
        const struct sfx_huff_dec *in_dc = &d->dc_huff[d->comp[c].dc_tbl];
        const struct sfx_huff_dec *in_ac = &d->ac_huff[d->comp[c].ac_tbl];
        sfx_u32 nv_dc = sfx_dht_complete_nvals(in_dc, 0);
        const sfx_u8 *db = nv_dc ? in_dc->bits : (c ? SFX_STD_DC_CHROMA_BITS : SFX_STD_DC_LUMA_BITS);
        const sfx_u8 *dv = nv_dc ? in_dc->huffval : SFX_STD_DC_LUMA_VAL;
        sfx_build_huff_enc(&e->dc_enc[c], db, dv);
        sfx_emit_dht_seg(e, (sfx_u8)c, db, dv, nv_dc ? nv_dc : 12u);
        sfx_u32 nv_ac = sfx_dht_complete_nvals(in_ac, 1);
        const sfx_u8 *ab = nv_ac ? in_ac->bits : (c ? SFX_STD_AC_CHROMA_BITS : SFX_STD_AC_LUMA_BITS);
        const sfx_u8 *av = nv_ac ? in_ac->huffval : (c ? SFX_STD_AC_CHROMA_VAL : SFX_STD_AC_LUMA_VAL);
        sfx_build_huff_enc(&e->ac_enc[c], ab, av);
        sfx_emit_dht_seg(e, (sfx_u8)(0x10u | c), ab, av, nv_ac ? nv_ac : 162u);
    }

    if (d->restart_interval > 0u) {
        sfx_enc_be16(e, 0xFFDDu);
        sfx_enc_be16(e, 4u);
        sfx_enc_be16(e, d->restart_interval);
    }

    sfx_enc_be16(e, 0xFFDAu);
    sfx_enc_be16(e, (sfx_u16)(6u + 2u * (sfx_u32)d->ncomp));
    sfx_enc_byte_raw(e, d->ncomp);
    for (sfx_u32 c = 0u; c < d->ncomp; c++) {
        sfx_enc_byte_raw(e, d->comp[c].id);
        sfx_enc_byte_raw(e, (sfx_u8)((c == 0u) ? 0x00u : 0x11u));
    }
    sfx_enc_byte_raw(e, 0u);
    sfx_enc_byte_raw(e, 63u);
    sfx_enc_byte_raw(e, 0u);
}

static void sfx_enc_finish(struct sfx_jpeg_enc *e) {
    sfx_enc_flush_bits(e);
    sfx_enc_be16(e, 0xFFD9u);
}

/* =========================================================================
 * Strip DCT Decode / Encode & Planar Strip IDCT / FDCT
 * ========================================================================= */

__attribute__((noinline)) static sfx_err_t sfx_decode_strip_dct(struct sfx_jpeg_dec *d, sfx_u32 strip_idx,
                                      sfx_s16 (*blks)[64], sfx_u64 *nzs, int all_zz) {
    sfx_u32 mcu_rows = (d->mcu_h == 16u) ? 1u : 2u;
    sfx_u32 my0 = strip_idx * mcu_rows;
    sfx_u32 y_per_mcu = (sfx_u32)d->comp[0].h_samp * (sfx_u32)d->comp[0].v_samp;
    sfx_u32 bi = 0u;

    for (sfx_u32 mr = 0u; mr < mcu_rows; mr++) {
        sfx_u32 my = my0 + mr;
        if (my >= d->mcus_y) break;
        for (sfx_u32 mx = 0u; mx < d->mcus_x; mx++) {
            if (d->restart_interval > 0u && d->mcu_since_rst == d->restart_interval) {
                sfx_consume_restart(d);
            }
            for (sfx_u32 yk = 0u; yk < y_per_mcu; yk++) {
                if (all_zz) {
                    if (!sfx_decode_block_zz(d, 0u, blks[bi], &nzs[bi])) return SFX_ERR_DECODE_SCAN;
                } else {
                    if (!sfx_decode_block(d, 0u, blks[bi])) return SFX_ERR_DECODE_SCAN;
                }
                bi++;
            }
            if (d->ncomp > 1u) {
                for (sfx_u32 c = 1u; c <= 2u; c++) {
                    if (all_zz) {
                        if (!sfx_decode_block_zz(d, c, blks[bi], &nzs[bi])) return SFX_ERR_DECODE_SCAN;
                    } else {
                        if (!sfx_decode_block(d, c, blks[bi])) return SFX_ERR_DECODE_SCAN;
                    }
                    bi++;
                }
            }
            d->mcu_since_rst++;
        }
    }
    return SFX_OK;
}

__attribute__((noinline)) static sfx_err_t sfx_encode_strip_dct(struct sfx_jpeg_enc *e, const struct sfx_jpeg_dec *d,
                                      sfx_u32 strip_idx,
                                      const sfx_s16 (*blks)[64], const sfx_u64 *nzs) {
    sfx_u32 mcu_rows = (d->mcu_h == 16u) ? 1u : 2u;
    sfx_u32 my0 = strip_idx * mcu_rows;
    sfx_u32 y_per_mcu = (sfx_u32)d->comp[0].h_samp * (sfx_u32)d->comp[0].v_samp;
    sfx_u32 bi = 0u;

    for (sfx_u32 mr = 0u; mr < mcu_rows; mr++) {
        sfx_u32 my = my0 + mr;
        if (my >= d->mcus_y) break;
        for (sfx_u32 mx = 0u; mx < d->mcus_x; mx++) {
            if (d->restart_interval > 0u && e->mcu_since_rst == d->restart_interval) {
                sfx_enc_emit_rst(e);
            }
            for (sfx_u32 yk = 0u; yk < y_per_mcu; yk++) {
                sfx_encode_block_zz(e, 0u, blks[bi], nzs[bi], 0u);
                bi++;
            }
            if (d->ncomp > 1u) {
                sfx_encode_block_zz(e, 1u, blks[bi], nzs[bi], 1u); bi++;
                sfx_encode_block_zz(e, 2u, blks[bi], nzs[bi], 1u); bi++;
            }
            e->mcu_since_rst++;
            if (e->overflow) return SFX_ERR_OUT_OVERFLOW;
        }
    }
    return SFX_OK;
}

static sfx_err_t sfx_encode_matte_strip(struct sfx_jpeg_enc *e, const struct sfx_jpeg_dec *d,
                                        sfx_u32 strip_idx) {
    sfx_u32 mcu_rows = (d->mcu_h == 16u) ? 1u : 2u;
    sfx_u32 my0 = strip_idx * mcu_rows;
    sfx_u32 y_per_mcu = (sfx_u32)d->comp[0].h_samp * (sfx_u32)d->comp[0].v_samp;

    sfx_u32 q0 = e->qt_enc[0][0];
    sfx_s32 qy = (sfx_s32)(((sfx_u64)(1024u + (q0 >> 1u)) * (sfx_u64)e->qt_recip[0][0]) >> 20);
    if (qy > 1023) qy = 1023;
    sfx_s16 y_zz[64], c_zz[64];
    y_zz[0] = (sfx_s16)(-qy);
    c_zz[0] = 0;

    for (sfx_u32 mr = 0u; mr < mcu_rows; mr++) {
        sfx_u32 my = my0 + mr;
        if (my >= d->mcus_y) break;
        for (sfx_u32 mx = 0u; mx < d->mcus_x; mx++) {
            if (d->restart_interval > 0u && e->mcu_since_rst == d->restart_interval) sfx_enc_emit_rst(e);
            for (sfx_u32 yk = 0u; yk < y_per_mcu; yk++) sfx_encode_block_zz(e, 0u, y_zz, 0ULL, 0u);
            if (d->ncomp > 1u) {
                sfx_encode_block_zz(e, 1u, c_zz, 0ULL, 1u);
                sfx_encode_block_zz(e, 2u, c_zz, 0ULL, 1u);
            }
            e->mcu_since_rst++;
            if (e->overflow) return SFX_ERR_OUT_OVERFLOW;
        }
    }
    return SFX_OK;
}

static inline int sfx_is_native_422(const struct sfx_jpeg_dec *d) {
    return (d->ncomp == 3u && d->h_max == 2u && d->v_max == 1u);
}

__attribute__((noinline)) static void sfx_dezigzag_sparse(const sfx_s16 zz[64], sfx_u64 nz, sfx_s16 nat[64]) {
    sfx_memzero(nat, 128u);
    nat[0] = zz[0];
    sfx_u64 m = nz & ~1ULL;
    while (m) {
        sfx_u32 z = (sfx_u32)__builtin_ctzll(m);
        m &= m - 1ULL;
        nat[SFX_ZIGZAG[z]] = zz[z];
    }
}

__attribute__((noinline)) static void sfx_dup_strip_rows(
    sfx_u8 *y, sfx_u32 ys, sfx_u8 *cb, sfx_u8 *cr, sfx_u32 cs,
    sfx_u32 pad_w, sfx_u32 cw, sfx_u32 from_r, sfx_u32 src_r)
{
    for (sfx_u32 r = from_r; r < SFX_STRIP_H; r++) {
        sfx_memcpy(y  + r * ys, y  + src_r * ys, pad_w);
        sfx_memcpy(cb + r * cs, cb + src_r * cs, cw);
        sfx_memcpy(cr + r * cs, cr + src_r * cs, cw);
    }
}

__attribute__((noinline)) static const sfx_s16 *sfx_fetch_idct_blk(
    struct sfx_jpeg_dec *d, sfx_u32 comp,
    const sfx_s16 (*opt_blks)[64], const sfx_u64 *opt_nzs, sfx_u32 *p_bi, sfx_s16 tmp[64])
{
    if (opt_blks) {
        sfx_u32 bi = (*p_bi)++;
        if (opt_nzs) { sfx_dezigzag_sparse(opt_blks[bi], opt_nzs[bi], tmp); return tmp; }
        return opt_blks[bi];
    }
    return sfx_decode_block(d, comp, tmp) ? tmp : (const sfx_s16 *)0;
}

__attribute__((noinline)) static sfx_err_t sfx_idct_strip_common(
    struct sfx_jpeg_dec *d, sfx_u32 strip_idx,
    const sfx_s16 (*opt_blks)[64], const sfx_u64 *opt_nzs,
    sfx_u8 *dst_y, sfx_u32 y_stride,
    sfx_u8 *dst_cb, sfx_u8 *dst_cr, sfx_u32 c_stride,
    int native_422)
{
    sfx_u32 y_base = strip_idx * SFX_STRIP_H;
    if (y_base >= d->height) return SFX_OK;

    sfx_u32 mcu_rows = (d->mcu_h == 16u) ? 1u : 2u;
    sfx_u32 my0 = strip_idx * mcu_rows;
    sfx_u32 pad_w = d->mcus_x * (sfx_u32)d->mcu_w;
    sfx_u32 cw = native_422 ? (pad_w >> 1) : pad_w;
    sfx_u32 bi = 0u;
    sfx_s16 tmp_coef[64];
    sfx_u8  cblk[8][8];
    const sfx_u16 *qt_y = d->qt[d->comp[0].qt_id];

    for (sfx_u32 mr = 0u; mr < mcu_rows; mr++) {
        sfx_u32 my = my0 + mr;
        sfx_u32 row_off = mr * (sfx_u32)d->mcu_h;
        if (my >= d->mcus_y) {
            sfx_dup_strip_rows(dst_y, y_stride, dst_cb, dst_cr, c_stride, pad_w, cw, row_off, row_off ? (row_off - 1u) : 0u);
            break;
        }
        for (sfx_u32 mx = 0u; mx < d->mcus_x; mx++) {
            if (!opt_blks && d->restart_interval > 0u && d->mcu_since_rst == d->restart_interval) {
                sfx_consume_restart(d);
            }
            sfx_u32 x0 = mx * (sfx_u32)d->mcu_w;
            for (sfx_u32 vy = 0u; vy < d->comp[0].v_samp; vy++) {
                for (sfx_u32 hx = 0u; hx < d->comp[0].h_samp; hx++) {
                    const sfx_s16 *cp = sfx_fetch_idct_blk(d, 0u, opt_blks, opt_nzs, &bi, tmp_coef);
                    if (!cp) return SFX_ERR_DECODE_SCAN;
                    sfx_idct_8x8(cp, qt_y, dst_y + (row_off + vy * 8u) * y_stride + x0 + hx * 8u, y_stride);
                }
            }
            if (d->ncomp == 1u) {
                for (sfx_u32 r = 0u; r < d->mcu_h; r++) {
                    sfx_memset_u8(dst_cb + (row_off + r) * c_stride + x0, 128u, d->mcu_w);
                    sfx_memset_u8(dst_cr + (row_off + r) * c_stride + x0, 128u, d->mcu_w);
                }
            } else {
                for (sfx_u32 c = 1u; c <= 2u; c++) {
                    const sfx_s16 *cp = sfx_fetch_idct_blk(d, c, opt_blks, opt_nzs, &bi, tmp_coef);
                    if (!cp) return SFX_ERR_DECODE_SCAN;
                    const sfx_u16 *qtc = d->qt[d->comp[c].qt_id];
                    sfx_u8 *plane = (c == 1u) ? dst_cb : dst_cr;
                    if (native_422) {
                        sfx_idct_8x8(cp, qtc, plane + row_off * c_stride + mx * 8u, c_stride);
                    } else if (d->h_max == 1u && d->v_max == 1u) {
                        sfx_idct_8x8(cp, qtc, plane + row_off * c_stride + x0, c_stride);
                    } else {
                        sfx_idct_8x8(cp, qtc, &cblk[0][0], 8u);
                        sfx_u32 hm = d->h_max, vm = d->v_max, rw = hm * 8u;
                        for (sfx_u32 r = 0u; r < 8u; r++) {
                            sfx_u8 row16[16];
                            const sfx_u8 *src_r = cblk[r];
                            if (hm == 2u) {
                                row16[0] = cblk[r][0]; row16[15] = cblk[r][7];
                                for (sfx_u32 i = 0u; i < 7u; i++) {
                                    sfx_u32 a = cblk[r][i], b = cblk[r][i + 1u];
                                    row16[2u * i + 1u] = (sfx_u8)((3u * a + b + 2u) >> 2);
                                    row16[2u * i + 2u] = (sfx_u8)((a + 3u * b + 2u) >> 2);
                                }
                                src_r = row16;
                            }
                            for (sfx_u32 vv = 0u; vv < vm; vv++)
                                sfx_memcpy(plane + (row_off + vm * r + vv) * c_stride + x0, src_r, rw);
                        }
                    }
                }
            }
            if (!opt_blks) d->mcu_since_rst++;
        }
    }

    sfx_u32 valid_rows = d->height - y_base;
    if (valid_rows > SFX_STRIP_H) valid_rows = SFX_STRIP_H;
    sfx_u32 valid_cw = native_422 ? ((d->width + 1u) >> 1) : d->width;
    for (sfx_u32 r = 0u; r < valid_rows; r++) {
        sfx_u8 *ry = dst_y + r * y_stride;
        sfx_u8 py = ry[d->width - 1u];
        for (sfx_u32 x = d->width; x < pad_w; x++) ry[x] = py;
        sfx_u8 *rcb = dst_cb + r * c_stride, *rcr = dst_cr + r * c_stride;
        sfx_u8 pcb = rcb[valid_cw - 1u], pcr = rcr[valid_cw - 1u];
        for (sfx_u32 x = valid_cw; x < cw; x++) { rcb[x] = pcb; rcr[x] = pcr; }
    }
    if (valid_rows < SFX_STRIP_H)
        sfx_dup_strip_rows(dst_y, y_stride, dst_cb, dst_cr, c_stride, pad_w, cw, valid_rows, valid_rows - 1u);
    return SFX_OK;
}

__attribute__((noinline)) static sfx_err_t sfx_fdct_strip_common(
    struct sfx_jpeg_enc *e, const struct sfx_jpeg_dec *d, sfx_u32 strip_idx,
    const sfx_u8 *src_y, sfx_u32 y_stride,
    const sfx_u8 *src_cb, const sfx_u8 *src_cr, sfx_u32 c_stride,
    int native_422,
    sfx_s16 (*out_blks)[64], sfx_u64 *out_nzs)
{
    sfx_u32 mcu_rows = (d->mcu_h == 16u) ? 1u : 2u;
    sfx_u32 my0 = strip_idx * mcu_rows;
    sfx_u32 bi = 0u;
    sfx_s16 tmp_zz[64];
    sfx_u8  cblk[8][8];

    for (sfx_u32 mr = 0u; mr < mcu_rows; mr++) {
        sfx_u32 my = my0 + mr;
        if (my >= d->mcus_y) break;
        sfx_u32 row_off = mr * (sfx_u32)d->mcu_h;
        for (sfx_u32 mx = 0u; mx < d->mcus_x; mx++) {
            if (!out_blks && d->restart_interval > 0u && e->mcu_since_rst == d->restart_interval) {
                sfx_enc_emit_rst(e);
            }
            sfx_u32 x0 = mx * (sfx_u32)d->mcu_w;
            for (sfx_u32 vy = 0u; vy < d->comp[0].v_samp; vy++) {
                for (sfx_u32 hx = 0u; hx < d->comp[0].h_samp; hx++) {
                    sfx_s16 *dst_z = out_blks ? out_blks[bi] : tmp_zz;
                    sfx_u64 nz = sfx_fdct_quant_8x8_zz(
                        src_y + (row_off + vy * 8u) * y_stride + x0 + hx * 8u, y_stride,
                        e->qt_enc[0], e->qt_recip[0], dst_z);
                    if (out_blks) { out_nzs[bi++] = nz; }
                    else          { sfx_encode_block_zz(e, 0u, dst_z, nz, 0u); }
                }
            }
            if (d->ncomp > 1u) {
                for (sfx_u32 c = 1u; c <= 2u; c++) {
                    const sfx_u8 *plane = (c == 1u) ? src_cb : src_cr;
                    sfx_s16 *dst_z = out_blks ? out_blks[bi] : tmp_zz;
                    sfx_u64 nz;
                    if (native_422) {
                        nz = sfx_fdct_quant_8x8_zz(plane + row_off * c_stride + mx * 8u, c_stride,
                                                   e->qt_enc[1], e->qt_recip[1], dst_z);
                    } else if (d->h_max == 1u && d->v_max == 1u) {
                        nz = sfx_fdct_quant_8x8_zz(plane + row_off * c_stride + x0, c_stride,
                                                   e->qt_enc[1], e->qt_recip[1], dst_z);
                    } else {
                        sfx_u32 hm = d->h_max, vm = d->v_max, sh = (hm - 1u) + (vm - 1u), rnd = 1u << (sh - 1u);
                        for (sfx_u32 r = 0u; r < 8u; r++) {
                            const sfx_u8 *p0 = plane + (row_off + vm * r) * c_stride + x0;
                            const sfx_u8 *p1 = (vm == 2u) ? (p0 + c_stride) : p0;
                            for (sfx_u32 i = 0u; i < 8u; i++) {
                                sfx_u32 s = (hm == 2u) ? ((sfx_u32)p0[2u*i] + p0[2u*i+1u]) : (sfx_u32)p0[i];
                                if (vm == 2u) s += (hm == 2u) ? ((sfx_u32)p1[2u*i] + p1[2u*i+1u]) : (sfx_u32)p1[i];
                                cblk[r][i] = (sfx_u8)((s + rnd) >> sh);
                            }
                        }
                        nz = sfx_fdct_quant_8x8_zz(&cblk[0][0], 8u, e->qt_enc[1], e->qt_recip[1], dst_z);
                    }
                    if (out_blks) { out_nzs[bi++] = nz; }
                    else          { sfx_encode_block_zz(e, c, dst_z, nz, 1u); }
                }
            }
            if (!out_blks) {
                e->mcu_since_rst++;
                if (e->overflow) return SFX_ERR_OUT_OVERFLOW;
            }
        }
    }
    return SFX_OK;
}

/* =========================================================================
 * Organic 35mm Coprime Grain Synthesis (Wave 19: Capped 24 Fine / 20 Classic+800T)
 * ========================================================================= */

static sfx_u32 sfx_isqrt64(sfx_u64 v) {
    sfx_u64 x = 0ULL, bit = 1ULL << 62;
    while (bit > v) bit >>= 2;
    while (bit != 0ULL) {
        if (v >= x + bit) { v -= x + bit; x = (x >> 1) + bit; }
        else              { x >>= 1; }
        bit >>= 2;
    }
    return (sfx_u32)x;
}

static void sfx_build_amp_luts(sfx_mode_t mode, sfx_u8 grain_level, sfx_u8 grain_halation,
                               sfx_u8 luma_lut[256], sfx_u8 chrm_lut[256]) {
    sfx_s32 la, ca;
    if (grain_level >= 1u && grain_level <= 9u) {
        static const sfx_u8 LA_LVL[10] = { 0u, 18u, 30u, 42u, 54u, 66u, 78u, 90u, 106u, 122u };
        la = (sfx_s32)LA_LVL[grain_level];
        ca = (grain_halation != 0u) ? (sfx_s32)(12u + grain_level * 2u) : 0;
    } else {
        la = (mode == SFX_MODE_GRAIN_800T) ? 90 :
             (mode == SFX_MODE_GRAIN_CLASSIC) ? 64 : 36;
        ca = (mode == SFX_MODE_GRAIN_800T) ? 22 : 0;
    }
    for (sfx_u32 y = 0u; y < 256u; y++) {
        sfx_s32 d = (sfx_s32)y - 122;
        sfx_s32 d2 = (d * d) >> 6;
        sfx_s32 bell = 224 - ((d2 * 204) >> 8);
        if (bell < 0) bell = 0;
        if (y > 210u) bell = (bell * (275 - (sfx_s32)y)) >> 6;
        sfx_s32 mw = 32 + bell;
        luma_lut[y] = (sfx_u8)((la * mw) >> 8);
        chrm_lut[y] = (sfx_u8)((ca * mw) >> 8);
    }
}

__attribute__((noinline)) static void sfx_blur_121_periodic(const sfx_s16 *src, sfx_s16 *tmp, sfx_s16 *dst, sfx_u32 n) {
    for (sfx_u32 y = 0u; y < n; y++) {
        const sfx_s16 *sr = src + y * n;
        sfx_s16 *tr = tmp + y * n;
        for (sfx_u32 x = 0u; x < n; x++) {
            sfx_u32 xl = (x == 0u) ? (n - 1u) : (x - 1u);
            sfx_u32 xr = (x + 1u == n) ? 0u : (x + 1u);
            tr[x] = (sfx_s16)(((sfx_s32)sr[xl] + 2 * (sfx_s32)sr[x] + (sfx_s32)sr[xr] + 2) >> 2);
        }
    }
    for (sfx_u32 y = 0u; y < n; y++) {
        const sfx_s16 *ru = tmp + ((y == 0u) ? (n - 1u) : (y - 1u)) * n;
        const sfx_s16 *rc = tmp + y * n;
        const sfx_s16 *rd = tmp + ((y + 1u == n) ? 0u : (y + 1u)) * n;
        sfx_s16 *dr = dst + y * n;
        for (sfx_u32 x = 0u; x < n; x++) {
            dr[x] = (sfx_s16)(((sfx_s32)ru[x] + 2 * (sfx_s32)rc[x] + (sfx_s32)rd[x] + 2) >> 2);
        }
    }
}

__attribute__((noinline)) static void sfx_gen_grain_tile(
    sfx_u32 p_blks, sfx_u32 style, sfx_u32 seed,
    sfx_u32 store_zz, sfx_u32 active_zz,
    sfx_s16 *out_dct, sfx_u8 *scratch_buf)
{
    sfx_u32 n = p_blks * 8u, nn = n * n;
    sfx_s16 *a = (sfx_s16 *)(void *)scratch_buf;
    sfx_s16 *b = a + nn;
    sfx_s16 *c = b + nn;

    sfx_u32 rng = seed ^ (p_blks * 0x9E3779B1u) ^ 0xA53C9E11u;
    if (rng == 0u) rng = 0x13579BDFu;
    for (sfx_u32 i = 0u; i < nn; i++) {
        rng ^= rng << 13; rng ^= rng >> 17; rng ^= rng << 5;
        sfx_s32 u0 = (sfx_s32)(rng & 0x7Fu), u1 = (sfx_s32)((rng >> 8) & 0x7Fu);
        sfx_s32 u2 = (sfx_s32)((rng >> 16) & 0x7Fu), u3 = (sfx_s32)((rng >> 24) & 0x7Fu);
        a[i] = (sfx_s16)(((u0 - u1) + (u2 - u3)) * 4);
    }

    sfx_blur_121_periodic(a, c, b, n);
    if (style == 0u) {
        for (sfx_u32 i = 0u; i < nn; i++) a[i] = (sfx_s16)((3 * (sfx_s32)b[i] + (sfx_s32)a[i]) >> 2);
    } else if (style == 1u) {
        sfx_blur_121_periodic(b, a, c, n);
        for (sfx_u32 i = 0u; i < nn; i++) a[i] = (sfx_s16)(((sfx_s32)b[i] + (sfx_s32)c[i]) >> 1);
    } else if (style == 2u) {
        sfx_blur_121_periodic(b, a, c, n);
        for (sfx_u32 i = 0u; i < nn; i++) a[i] = (sfx_s16)(((sfx_s32)b[i] + 3 * (sfx_s32)c[i]) >> 2);
    } else {
        sfx_blur_121_periodic(b, a, c, n);
        for (sfx_u32 i = 0u; i < nn; i++) a[i] = c[i];
    }

    sfx_s64 sum = 0;
    for (sfx_u32 i = 0u; i < nn; i++) sum += (sfx_s64)a[i];
    sfx_s32 mean = (sfx_s32)(sum / (sfx_s64)nn);
    sfx_u64 sq = 0ULL;
    for (sfx_u32 i = 0u; i < nn; i++) {
        sfx_s32 v = (sfx_s32)a[i] - mean;
        a[i] = (sfx_s16)v;
        sq += (sfx_u64)((sfx_s64)v * (sfx_s64)v);
    }
    sfx_u32 rms_q8 = sfx_isqrt64((sq << 16) / (sfx_u64)nn);
    if (rms_q8 < 16u) rms_q8 = 16u;
    sfx_u32 gain_q8 = (20u * 65536u) / rms_q8;

    sfx_u8 *img = (sfx_u8 *)(void *)b;
    for (sfx_u32 i = 0u; i < nn; i++) {
        sfx_s32 v = (sfx_s32)a[i];
        sfx_s32 s = (v >= 0) ? (sfx_s32)(((sfx_u64)(sfx_u32)v * gain_q8 + 128ULL) >> 8)
                             : -(sfx_s32)(((sfx_u64)(sfx_u32)(-v) * gain_q8 + 128ULL) >> 8);
        if (s < -112) s = -112;
        if (s >  112) s =  112;
        img[i] = (sfx_u8)(128 + s);
    }

    sfx_u16 qt1[64];
    sfx_u32 qr1[64];
    for (sfx_u32 i = 0u; i < 64u; i++) { qt1[i] = 1u; qr1[i] = 1u << 20; }

    sfx_s16 zz[64];
    sfx_u32 taper_lo = (active_zz > 4u) ? (active_zz - 4u) : active_zz;
    for (sfx_u32 by = 0u; by < p_blks; by++) {
        for (sfx_u32 bx = 0u; bx < p_blks; bx++) {
            (void)sfx_fdct_quant_8x8_zz(img + (by * 8u) * n + bx * 8u, n, qt1, qr1, zz);
            sfx_s16 *dst = out_dct + (by * p_blks + bx) * store_zz;
            for (sfx_u32 z = 0u; z < store_zz; z++) {
                if (z >= active_zz) dst[z] = 0;
                else if (z >= taper_lo) dst[z] = (sfx_s16)((zz[z] * (sfx_s32)(active_zz - z)) / 5);
                else dst[z] = zz[z];
            }
        }
    }
}

__attribute__((noinline)) static void sfx_build_grain_sheet(
    struct sfx_workspace *ws, sfx_mode_t mode, sfx_u32 seed)
{
    struct sfx_grain_sheet *gs = &ws->grain;
    sfx_u8 gl = ws->grain_level;
    sfx_u32 style_y, act_y;
    int do_c;
    if (gl >= 1u && gl <= 9u) {
        style_y = (gl <= 3u) ? 0u : ((gl <= 6u) ? 1u : 2u);
        act_y   = (gl <= 3u) ? 24u : 20u;
        do_c    = (ws->grain_halation != 0u && ws->dec1.ncomp > 1u);
    } else {
        style_y = (mode == SFX_MODE_GRAIN_800T) ? 2u :
                  (mode == SFX_MODE_GRAIN_CLASSIC) ? 1u : 0u;
        act_y   = (mode == SFX_MODE_GRAIN_FINE) ? 24u : 20u;
        do_c    = (mode == SFX_MODE_GRAIN_800T && ws->dec1.ncomp > 1u);
    }
    gs->y_zz_cnt    = SFX_GRAIN_YZZ; /* 24 (mult of 8: 3 NEON passes instead of 5!) */
    gs->c_zz_cnt    = do_c ? SFX_GRAIN_CZZ : 0u;

    sfx_gen_grain_tile(SFX_GRAIN_P1, style_y, seed ^ 0x11111111u, SFX_GRAIN_YZZ, act_y,
                       &gs->y13[0][0], ws->st_pool);
    sfx_gen_grain_tile(SFX_GRAIN_P2, style_y, seed ^ 0x22222222u, SFX_GRAIN_YZZ, act_y,
                       &gs->y17[0][0], ws->st_pool);
    if (gs->c_zz_cnt > 0u) {
        sfx_gen_grain_tile(SFX_GRAIN_P1, 3u, seed ^ 0x33333333u, SFX_GRAIN_CZZ, 15u,
                           &gs->c13[0][0], ws->st_pool);
        sfx_gen_grain_tile(SFX_GRAIN_P2, 3u, seed ^ 0x44444444u, SFX_GRAIN_CZZ, 15u,
                           &gs->c17[0][0], ws->st_pool);
    }

    for (sfx_u32 z = 0u; z < SFX_GRAIN_YZZ; z++) {
        sfx_u32 q = ws->enc.qt_enc[0][SFX_ZIGZAG[z]];
        gs->inv_qy[z] = (65536u + (q >> 1)) / q;
    }
    sfx_u32 q0y = ws->enc.qt_enc[0][0];
    gs->dc_min_y = (sfx_s16)(-(sfx_s32)(1024u / q0y));
    gs->dc_max_y = (sfx_s16)((sfx_s32)(1016u / q0y));

    if (gs->c_zz_cnt > 0u) {
        for (sfx_u32 z = 0u; z < SFX_GRAIN_CZZ; z++) {
            sfx_u32 q = ws->enc.qt_enc[1][SFX_ZIGZAG[z]];
            gs->inv_qc[z] = (65536u + (q >> 1)) / q;
        }
        sfx_u32 q0c = ws->enc.qt_enc[1][0];
        gs->dc_min_c = (sfx_s16)(-(sfx_s32)(1024u / q0c));
        gs->dc_max_c = (sfx_s16)((sfx_s32)(1016u / q0c));
    }
}

/* =========================================================================
 * 800T Highlight-Only Spatial NEON Halation, Gallery Frame & Anamorphic
 * ========================================================================= */

static int sfx_strip_maybe_has_hi(
    const struct sfx_jpeg_dec *d, sfx_u32 strip_idx,
    const sfx_s16 (*blks)[64], const sfx_u64 *nzs,
    sfx_s32 dc_thr, sfx_s32 ac_thr)
{
    sfx_u32 mcu_rows = (d->mcu_h == 16u) ? 1u : 2u;
    sfx_u32 my0 = strip_idx * mcu_rows;
    sfx_u32 y_per = (sfx_u32)d->comp[0].h_samp * (sfx_u32)d->comp[0].v_samp;
    sfx_u32 c_skip = (d->ncomp > 1u) ? 2u : 0u;
    const sfx_u16 *qt_y = d->qt[d->comp[0].qt_id];
    sfx_u32 q0 = (sfx_u32)qt_y[0];
    sfx_u32 bi = 0u;

    for (sfx_u32 mr = 0u; mr < mcu_rows; mr++) {
        if (my0 + mr >= d->mcus_y) break;
        for (sfx_u32 mx = 0u; mx < d->mcus_x; mx++) {
            for (sfx_u32 yk = 0u; yk < y_per; yk++) {
                const sfx_s16 *blk = blks[bi];
                sfx_s32 ydc = 128 + (((sfx_s32)blk[0] * (sfx_s32)q0 + 4) >> 3);
                if (ydc > dc_thr) return 1;
                sfx_u64 m = nzs[bi] & 0x7FFEULL;
                if (m) {
                    sfx_s32 ac_l1 = 0;
                    while (m) {
                        sfx_u32 z = (sfx_u32)__builtin_ctzll(m);
                        m &= m - 1ULL;
                        sfx_s32 v = blk[z];
                        if (v < 0) v = -v;
                        ac_l1 += v * (sfx_s32)qt_y[SFX_ZIGZAG[z]];
                    }
                    if (ydc + (ac_l1 >> 1) > ac_thr) return 1;
                }
                bi++;
            }
            bi += c_skip;
        }
    }
    return 0;
}

__attribute__((noinline)) static void sfx_halation_prep_buf(
    const sfx_u8 *y_buf, sfx_u32 y_stride,
    const sfx_u8 *cr_buf, sfx_u32 c_stride, int native_422,
    sfx_u16 *hal_h_buf, sfx_u32 h_stride, sfx_u8 hal_any[SFX_STRIP_H],
    sfx_u32 width, sfx_u32 hi_thr, int red_boost)
{
    sfx_u32 hw = (width + 1u) >> 1;
    sfx_u32 rad = hw / 140u;
    if (rad < 3u) rad = 3u;
    if (rad > 28u) rad = 28u;
    sfx_u32 win = 2u * rad + 1u;
    sfx_u32 inv_win = (65536u + (win >> 1)) / win;

    for (sfx_u32 r = 0u; r < SFX_STRIP_H; r++) {
        const sfx_u8 *yp  = y_buf + r * y_stride;
        const sfx_u8 *crp = cr_buf + r * c_stride;
        sfx_u16 *hp = hal_h_buf + r * h_stride;
        sfx_u32 any_hi = 0u, hx = 0u;

        while (hx < hw) {
#if 0
            (void)0;
#endif
            sfx_u32 x0 = hx * 2u, x1 = (x0 + 1u < width) ? (x0 + 1u) : x0;
            sfx_u32 ym = ((sfx_u32)yp[x0] + (sfx_u32)yp[x1]) >> 1;
            if (ym > hi_thr) {
                sfx_u32 ex = ym - hi_thr, boost = 16u;
                if (red_boost) {
                    sfx_u32 crm = native_422 ? (sfx_u32)crp[hx]
                                             : (((sfx_u32)crp[x0] + (sfx_u32)crp[x1]) >> 1);
                    if (crm > 128u) boost = 16u + ((crm - 128u) >> 3);
                }
                sfx_u32 hv = (ex * ex * boost) >> 4;
                if (hv > 16383u) hv = 16383u;
                hp[hx] = (sfx_u16)hv;
                any_hi = 1u;
            } else hp[hx] = 0u;
            hx++;
        }

        for (sfx_u32 k = hw; k < h_stride; k++) hp[k] = 0u;
        hal_any[r] = (sfx_u8)any_hi;
        if (!any_hi) continue;

        for (sfx_u32 pass = 0u; pass < 2u; pass++) {
            sfx_u32 acc = (rad + 1u) * (sfx_u32)hp[0];
            for (sfx_u32 k = 1u; k <= rad; k++) acc += hp[(k < hw) ? k : (hw - 1u)];
            sfx_u16 prev_buf[32];
            for (sfx_u32 k = 0u; k < rad; k++) prev_buf[k] = hp[0];
            sfx_u32 ri = 0u;
            for (sfx_u32 i = 0u; i < hw; i++) {
                sfx_u16 orig_cur = hp[i], left_v = prev_buf[ri];
                prev_buf[ri] = orig_cur;
                if (++ri == rad) ri = 0u;
                hp[i] = (sfx_u16)((acc * inv_win) >> 16);
                sfx_u32 ridx = (i + rad + 1u < hw) ? (i + rad + 1u) : (hw - 1u);
                sfx_u16 right_v = (ridx == i) ? orig_cur : hp[ridx];
                acc = acc + (sfx_u32)right_v - (sfx_u32)left_v;
            }
        }
    }
}

__attribute__((noinline)) static const sfx_u16 *sfx_hal_row_ptr(
    const sfx_u16 *prev_h, const sfx_u16 *cur_h, const sfx_u16 *next_h,
    sfx_u32 h_stride, int rel)
{
    if (rel < 0) return prev_h + (sfx_u32)(16 + rel) * h_stride;
    if (rel >= 16) return next_h + (sfx_u32)(rel - 16) * h_stride;
    return cur_h + (sfx_u32)rel * h_stride;
}

__attribute__((noinline)) static sfx_u8 sfx_hal_row_any(
    const sfx_u8 prev_any[SFX_STRIP_H], const sfx_u8 cur_any[SFX_STRIP_H],
    const sfx_u8 next_any[SFX_STRIP_H], int rel)
{
    if (rel < 0) return prev_any[16 + rel];
    if (rel >= 16) return next_any[rel - 16];
    return cur_any[rel];
}

/* Wave 33.2 Fuji-style Color Chrome: deepens luminance of saturated colors while keeping skin & neutrals untouched! */
__attribute__((noinline)) static void sfx_apply_color_chrome_strip(
    sfx_u8 *y_buf, sfx_u32 y_stride,
    const sfx_u8 *cb_buf, const sfx_u8 *cr_buf, sfx_u32 c_stride,
    int native_422, sfx_u32 pad_w, sfx_u8 ncomp, sfx_u8 chrome)
{
    if (ncomp <= 1u || chrome == 0u) return;
    sfx_u32 k_mul = (chrome >= 2u) ? 26u : 14u;
    sfx_s32 max_dy = (chrome >= 2u) ? 36 : 20;
    for (sfx_u32 r = 0u; r < SFX_STRIP_H; r++) {
        sfx_u8 *ry = y_buf + r * y_stride;
        const sfx_u8 *rcb = cb_buf + r * c_stride;
        const sfx_u8 *rcr = cr_buf + r * c_stride;
        for (sfx_u32 px = 0u; px < pad_w; px++) {
            sfx_u32 cx = native_422 ? (px >> 1) : px;
            sfx_s32 dcb = (sfx_s32)rcb[cx] - 128;
            sfx_s32 dcr = (sfx_s32)rcr[cx] - 128;
            sfx_u32 sat2 = (sfx_u32)(dcb * dcb + dcr * dcr);
            if (sat2 <= 625u) continue;
            sfx_s32 yv = (sfx_s32)ry[px];
            if (yv <= 24 || yv >= 246) continue;
            sfx_u32 lw = (sfx_u32)((yv < 136) ? (yv - 24) : (246 - yv));
            sfx_u32 ex = sat2 - 625u;
            if (ex > 12000u) ex = 12000u;
            sfx_s32 dy = (sfx_s32)((ex * lw * k_mul) >> 19);
            if (dy > max_dy) dy = max_dy;
            if (dy > yv) dy = yv;
            ry[px] = (sfx_u8)(yv - dy);
        }
    }
}

static const sfx_u8 SFX_MIST_MUL[4] = { 0u, 5u, 9u, 11u };
static const sfx_u8 SFX_MIST_CAP[4] = { 0u, 44u, 72u, 96u };

__attribute__((noinline)) static void sfx_bloom_chroma_px(
    sfx_u8 *pcb, sfx_u8 *pcr, sfx_u32 hval, sfx_s32 yv, int has_halo, sfx_u8 mist_mode)
{
    sfx_s32 base = (sfx_s32)hval * (255 - yv);
    if (has_halo) {
        sfx_s32 glow = base >> 12;
        if (glow > 64) glow = 64;
        *pcr = sfx_clamp_u8((sfx_s32)*pcr + glow);
        *pcb = sfx_clamp_u8((sfx_s32)*pcb - ((glow * 5) >> 4));
    }
    if (mist_mode >= 2u) {
        sfx_s32 mg = (base * (sfx_s32)SFX_MIST_MUL[mist_mode]) >> 15;
        sfx_s32 cap = (sfx_s32)SFX_MIST_CAP[mist_mode];
        if (mg > cap) mg = cap;
        if (mg > 4) {
            sfx_s32 vs = (mist_mode == 3u) ? ((mg * 3) >> 1) : mg;
            if (vs > 96) vs = 96;
            *pcb = (sfx_u8)((sfx_s32)*pcb + (((128 - (sfx_s32)*pcb) * vs) >> 9));
            *pcr = (sfx_u8)((sfx_s32)*pcr + (((128 - (sfx_s32)*pcr) * vs) >> 9));
        }
    }
}

__attribute__((noinline)) static void sfx_800t_halo_only_inplace(
    sfx_u8 *y_buf, sfx_u32 y_stride,
    sfx_u8 *cb_buf, sfx_u8 *cr_buf, sfx_u32 c_stride, int native_422,
    const sfx_u16 *prev_h, const sfx_u8 prev_any[SFX_STRIP_H],
    const sfx_u16 *cur_h,  const sfx_u8 cur_any[SFX_STRIP_H],
    const sfx_u16 *next_h, const sfx_u8 next_any[SFX_STRIP_H],
    sfx_u32 h_stride,
    sfx_u32 *v_acc_t, sfx_u32 *v_acc_sl, sfx_u32 *v_acc_sr, sfx_u16 *hv_row,
    sfx_u32 pad_w, sfx_u32 width, sfx_u8 ncomp, int has_halo, sfx_u8 mist_mode)
{
    sfx_u32 hw = (width + 1u) >> 1;
    sfx_s32 vrad = (sfx_s32)(hw / 140u);
    if (vrad < 3) vrad = 3;
    if (vrad > 15) vrad = 15;
    sfx_u32 wsum = (sfx_u32)((vrad + 1) * (vrad + 1));
    sfx_u32 inv_wsum = (65536u + (wsum >> 1)) / wsum;

    sfx_memzero(v_acc_t, h_stride * 4u); sfx_memzero(v_acc_sl, h_stride * 4u); sfx_memzero(v_acc_sr, h_stride * 4u);
    for (int dy = -vrad; dy <= vrad + 1; dy++) {
        if (!sfx_hal_row_any(prev_any, cur_any, next_any, dy)) continue;
        const sfx_u16 *src_h = sfx_hal_row_ptr(prev_h, cur_h, next_h, h_stride, dy);
        sfx_u32 wt = (dy <= vrad) ? (sfx_u32)(vrad + 1 - ((dy < 0) ? -dy : dy)) : 0u;
        int in_l = (dy <= 0), in_r = (dy >= 1);
#if 0 /* compact bit-exact integer accumulator (-550 B for Wave 45 L37 budget) */
        uint16x4_t vwt = vdup_n_u16((sfx_u16)wt);
        for (sfx_u32 hx = 0u; hx < h_stride; hx += 8u) {
            uint16x8_t sv = vld1q_u16(src_h + hx);
            uint32x4_t s0 = vmovl_u16(vget_low_u16(sv)), s1 = vmovl_u16(vget_high_u16(sv));
            if (wt) {
                vst1q_u32(v_acc_t + hx,      vmlal_u16(vld1q_u32(v_acc_t + hx),      vget_low_u16(sv),  vwt));
                vst1q_u32(v_acc_t + hx + 4u, vmlal_u16(vld1q_u32(v_acc_t + hx + 4u), vget_high_u16(sv), vwt));
            }
            if (in_l) {
                vst1q_u32(v_acc_sl + hx,      vaddq_u32(vld1q_u32(v_acc_sl + hx),      s0));
                vst1q_u32(v_acc_sl + hx + 4u, vaddq_u32(vld1q_u32(v_acc_sl + hx + 4u), s1));
            }
            if (in_r) {
                vst1q_u32(v_acc_sr + hx,      vaddq_u32(vld1q_u32(v_acc_sr + hx),      s0));
                vst1q_u32(v_acc_sr + hx + 4u, vaddq_u32(vld1q_u32(v_acc_sr + hx + 4u), s1));
            }
        }
#else
        for (sfx_u32 hx = 0u; hx < hw; hx++) {
            sfx_u32 v = src_h[hx];
            if (wt)   v_acc_t[hx]  += v * wt;
            if (in_l) v_acc_sl[hx] += v;
            if (in_r) v_acc_sr[hx] += v;
        }
#endif
    }

    for (sfx_u32 r = 0u; r < SFX_STRIP_H; r++) {
#if 0 /* compact bit-exact integer accumulator (-550 B for Wave 45 L37 budget) */
        uint32x4_t vinv = vdupq_n_u32(inv_wsum);
        for (sfx_u32 hx = 0u; hx < h_stride; hx += 8u) {
            uint32x4_t p0 = vmulq_u32(vld1q_u32(v_acc_t + hx),      vinv);
            uint32x4_t p1 = vmulq_u32(vld1q_u32(v_acc_t + hx + 4u), vinv);
            vst1q_u16(hv_row + hx, vcombine_u16(vshrn_n_u32(p0, 16), vshrn_n_u32(p1, 16)));
        }
#else
        for (sfx_u32 hx = 0u; hx < hw; hx++) hv_row[hx] = (sfx_u16)((v_acc_t[hx] * inv_wsum) >> 16);
#endif
        if (r + 1u < SFX_STRIP_H) {
            int need_s_upd = (r + 2u < SFX_STRIP_H);
            const sfx_u16 *h_add_l = need_s_upd ? sfx_hal_row_ptr(prev_h, cur_h, next_h, h_stride, (int)r + 1) : 0;
            const sfx_u16 *h_sub_l = need_s_upd ? sfx_hal_row_ptr(prev_h, cur_h, next_h, h_stride, (int)r - vrad) : 0;
            const sfx_u16 *h_add_r = need_s_upd ? sfx_hal_row_ptr(prev_h, cur_h, next_h, h_stride, (int)r + vrad + 2) : 0;
#if 0 /* compact bit-exact integer accumulator (-550 B for Wave 45 L37 budget) */
            for (sfx_u32 i = 0u; i < h_stride; i += 8u) {
                uint32x4_t sl0 = vld1q_u32(v_acc_sl + i), sl1 = vld1q_u32(v_acc_sl + i + 4u);
                uint32x4_t sr0 = vld1q_u32(v_acc_sr + i), sr1 = vld1q_u32(v_acc_sr + i + 4u);
                vst1q_u32(v_acc_t + i,      vsubq_u32(vaddq_u32(vld1q_u32(v_acc_t + i),      sr0), sl0));
                vst1q_u32(v_acc_t + i + 4u, vsubq_u32(vaddq_u32(vld1q_u32(v_acc_t + i + 4u), sr1), sl1));
                if (need_s_upd) {
                    uint16x8_t al = vld1q_u16(h_add_l + i), subl = vld1q_u16(h_sub_l + i), ar = vld1q_u16(h_add_r + i);
                    uint32x4_t al0 = vmovl_u16(vget_low_u16(al)), al1 = vmovl_u16(vget_high_u16(al));
                    vst1q_u32(v_acc_sl + i,      vsubq_u32(vaddq_u32(sl0, al0), vmovl_u16(vget_low_u16(subl))));
                    vst1q_u32(v_acc_sl + i + 4u, vsubq_u32(vaddq_u32(sl1, al1), vmovl_u16(vget_high_u16(subl))));
                    vst1q_u32(v_acc_sr + i,      vsubq_u32(vaddq_u32(sr0, vmovl_u16(vget_low_u16(ar))),  al0));
                    vst1q_u32(v_acc_sr + i + 4u, vsubq_u32(vaddq_u32(sr1, vmovl_u16(vget_high_u16(ar))), al1));
                }
            }
#else
            for (sfx_u32 i = 0u; i < hw; i++) {
                sfx_u32 sl = v_acc_sl[i], sr = v_acc_sr[i];
                v_acc_t[i] = v_acc_t[i] + sr - sl;
                if (need_s_upd) {
                    sfx_u32 al = h_add_l[i];
                    v_acc_sl[i] = sl + al - h_sub_l[i];
                    v_acc_sr[i] = sr + h_add_r[i] - al;
                }
            }
#endif
        }

        sfx_u8 *ry = y_buf + r * y_stride, *rcb = cb_buf + r * c_stride, *rcr = cr_buf + r * c_stride;
        for (sfx_u32 x = 0u; x < pad_w; x += 8u) {
            sfx_u32 gx = x >> 1;
            if (gx >= hw) break;
            sfx_u64 h_any = (gx + 4u <= hw) ? *(const sfx_u64_a *)(hv_row + gx) : 1ULL;
            sfx_u16 h_end = (gx + 4u < hw) ? hv_row[gx + 4u] : 0u;
            if ((h_any | (sfx_u64)h_end) == 0ULL) continue;

            sfx_u8 y_orig8[8];
            for (sfx_u32 k = 0u; k < 8u && x + k < pad_w; k++) y_orig8[k] = ry[x + k];
            for (sfx_u32 k = 0u; k < 8u && x + k < pad_w; k++) {
                sfx_u32 px = x + k, hx0 = px >> 1;
                if (hx0 >= hw) hx0 = hw - 1u;
                sfx_u32 hx1 = (hx0 + 1u < hw) ? (hx0 + 1u) : hx0;
                sfx_u32 hval = (px & 1u) ? (((sfx_u32)hv_row[hx0] + hv_row[hx1]) >> 1) : (sfx_u32)hv_row[hx0];
                sfx_s32 yv = (sfx_s32)y_orig8[k];
                if (hval > 0u && yv < 255) {
                    sfx_s32 dy = 0;
                    if (has_halo) {
                        sfx_s32 glow = ((sfx_s32)hval * (255 - yv)) >> 12;
                        if (glow > 64) glow = 64;
                        dy += (glow * 7) >> 4;
                    }
                    if (mist_mode != 0u) {
                        sfx_s32 mg = ((sfx_s32)hval * (255 - yv) * (sfx_s32)SFX_MIST_MUL[mist_mode]) >> 15;
                        sfx_s32 cap = (sfx_s32)SFX_MIST_CAP[mist_mode];
                        if (mg > cap) mg = cap;
                        dy += mg + ((mist_mode == 3u) ? (mg >> 3) : 0);
                    }
                    ry[px] = sfx_clamp_u8(yv + dy);
                    if (ncomp > 1u && !native_422 && (has_halo || mist_mode >= 2u)) {
                        sfx_bloom_chroma_px(&rcb[px], &rcr[px], hval, yv, has_halo, mist_mode);
                    }
                }
            }
            if (ncomp > 1u && native_422 && (has_halo || mist_mode >= 2u)) {
                for (sfx_u32 k = 0u; k < 4u; k++) {
                    sfx_u32 hxk = gx + k;
                    if (hxk < hw && hv_row[hxk] > 0u) {
                        sfx_s32 ym = ((sfx_s32)y_orig8[2u * k] + (sfx_s32)y_orig8[2u * k + 1u]) >> 1;
                        if (ym < 255) sfx_bloom_chroma_px(&rcb[hxk], &rcr[hxk], hv_row[hxk], ym, has_halo, mist_mode);
                    }
                }
            }
        }
    }
}

__attribute__((noinline)) static void sfx_800t_p1_strip(
    struct sfx_jpeg_dec *d, sfx_u32 strip_idx,
    const sfx_s16 (*dct)[64], const sfx_u64 *nzs,
    sfx_u8 *pix_y, sfx_u32 y_stride,
    sfx_u8 *pix_cb, sfx_u8 *pix_cr, sfx_u32 c_stride, int native_422,
    sfx_u16 *hal_h, sfx_u32 h_stride, sfx_u8 hal_any[SFX_STRIP_H],
    volatile sfx_u8 *out_has_pix, int has_halo, sfx_u8 mist_mode)
{
    if (!has_halo && mist_mode == 0u) {
        sfx_memzero(hal_any, SFX_STRIP_H);
        *out_has_pix = 0u;
        return;
    }
    sfx_u32 hi_thr = (mist_mode == (sfx_u8)SFX_MIST_WHITE_HDF) ? 160u :
                     (mist_mode != 0u) ? 176u : 188u;
    if (!sfx_strip_maybe_has_hi(d, strip_idx, dct, nzs, (sfx_s32)hi_thr - 30, (sfx_s32)hi_thr - 2)) {
        sfx_memzero(hal_any, SFX_STRIP_H);
        if (*out_has_pix) {
            sfx_memzero(hal_h, SFX_STRIP_H * h_stride * 2u);
            *out_has_pix = 0u;
        }
        return;
    }
    (void)sfx_idct_strip_common(d, strip_idx, dct, nzs, pix_y, y_stride, pix_cb, pix_cr, c_stride, native_422);
    sfx_halation_prep_buf(pix_y, y_stride, pix_cr, c_stride, native_422, hal_h, h_stride, hal_any, d->width, hi_thr, has_halo);
    *out_has_pix = 1u;
}

__attribute__((noinline)) static void sfx_800t_p2_strip(
    struct sfx_jpeg_dec *d, struct sfx_jpeg_enc *e, sfx_u32 strip_idx,
    const struct sfx_grain_sheet *gs, sfx_u32 q_scale_pct,
    const sfx_u8 luma_lut[256], const sfx_u8 chrm_lut[256],
    sfx_s16 (*dct)[64], sfx_u64 *nzs, sfx_u8 cur_has_pix,
    sfx_u8 *pix_y, sfx_u32 y_stride,
    sfx_u8 *pix_cb, sfx_u8 *pix_cr, sfx_u32 c_stride, int native_422,
    const sfx_u16 *prev_h, const sfx_u8 prev_any[SFX_STRIP_H],
    const sfx_u16 *cur_h,  const sfx_u8 cur_any[SFX_STRIP_H],
    const sfx_u16 *next_h, const sfx_u8 next_any[SFX_STRIP_H], sfx_u32 h_stride,
    sfx_u32 *v_acc_t, sfx_u32 *v_acc_sl, sfx_u32 *v_acc_sr, sfx_u16 *hv_row,
    sfx_u32 pad_w, int has_halo, sfx_u8 mist_mode, sfx_u8 color_chrome, int has_grain)
{
    int any_halo = 0;
    if (has_halo || mist_mode != 0u) {
        sfx_u32 hw = (d->width + 1u) >> 1;
        sfx_s32 vrad = (sfx_s32)(hw / 140u);
        if (vrad < 3) vrad = 3;
        if (vrad > 15) vrad = 15;
        for (int rel = -vrad; rel <= 15 + vrad; rel++) {
            if (sfx_hal_row_any(prev_any, cur_any, next_any, rel)) { any_halo = 1; break; }
        }
    }

    int need_spatial = (any_halo || color_chrome != 0u ||
                        (!has_grain && (q_scale_pct != 100u ||
                                        (d->ncomp > 2u && d->comp[2].qt_id != d->comp[1].qt_id))));
    int already_requant = 0;
    if (need_spatial) {
        if (!cur_has_pix) {
            (void)sfx_idct_strip_common(d, strip_idx, (const sfx_s16 (*)[64])dct, nzs,
                                        pix_y, y_stride, pix_cb, pix_cr, c_stride, native_422);
        }
        if (color_chrome != 0u) {
            sfx_apply_color_chrome_strip(pix_y, y_stride, pix_cb, pix_cr, c_stride,
                                         native_422, pad_w, d->ncomp, color_chrome);
        }
        if (any_halo) {
            sfx_800t_halo_only_inplace(
                pix_y, y_stride, pix_cb, pix_cr, c_stride, native_422,
                prev_h, prev_any, cur_h, cur_any, next_h, next_any, h_stride,
                v_acc_t, v_acc_sl, v_acc_sr, hv_row, pad_w, d->width, d->ncomp,
                has_halo, mist_mode);
        }
        (void)sfx_fdct_strip_common(e, d, strip_idx,
                                    pix_y, y_stride, pix_cb, pix_cr, c_stride, native_422,
                                    dct, nzs);
        already_requant = 1;
    }
    if (has_grain) {
        sfx_dct_grain_strip(d, e, strip_idx, gs, q_scale_pct, already_requant,
                            luma_lut, chrm_lut, (gs->c_zz_cnt > 0u) ? 1 : 0, dct, nzs);
    }
}

__attribute__((noinline)) static void sfx_dexp_compute_strip_mcu(
    const struct sfx_jpeg_dec *d2, const struct sfx_jpeg_dec *d1,
    const struct sfx_jpeg_enc *e, sfx_u32 strip_idx,
    const sfx_u16 inv_wsum[560], int is_max_luma,
    sfx_s16 (*blks1)[64], const sfx_s16 (*blks2)[64],
    sfx_u64 *out_nzs)
{
    sfx_u32 mcu_rows = (d1->mcu_h == 16u) ? 1u : 2u;
    sfx_u32 my0 = strip_idx * mcu_rows;
    sfx_u32 bpm = (sfx_u32)d1->comp[0].h_samp * (sfx_u32)d1->comp[0].v_samp + (d1->ncomp > 1u ? 2u : 0u);
    sfx_u32 bi = 0u;
    for (sfx_u32 mr = 0u; mr < mcu_rows; mr++) {
        if (my0 + mr >= d1->mcus_y) break;
        for (sfx_u32 mx = 0u; mx < d1->mcus_x; mx++) {
            sfx_dexp_blend_mcu(d2, d1, e, inv_wsum, is_max_luma, blks1 + bi, blks2 + bi, out_nzs + bi);
            bi += bpm;
        }
    }
}

__attribute__((noinline)) static void sfx_frame_patch_blk8(
    sfx_s16 *blk, sfx_u64 *nz, const sfx_u16 *qt_in,
    const sfx_u16 *qt_out, const sfx_u32 *qr_out,
    sfx_u32 x0, sfx_u32 y0, sfx_u32 sx, sfx_u32 sy,
    const sfx_u32 lim[8], sfx_u8 v_mat, sfx_u8 v_hl)
{
    sfx_s16 nat[64];
    sfx_u8  blk8[8][8];
    sfx_dezigzag_sparse(blk, *nz, nat);
    sfx_idct_8x8(nat, qt_in, &blk8[0][0], 8u);
    for (sfx_u32 r = 0u; r < 8u; r++) {
        sfx_u32 yy = y0 + r * sy;
        for (sfx_u32 c = 0u; c < 8u; c++) {
            sfx_u32 xx = x0 + c * sx;
            if (xx < lim[0] || xx >= lim[1] || yy < lim[2] || yy >= lim[3]) blk8[r][c] = v_mat;
            else if (xx < lim[4] || xx >= lim[5] || yy < lim[6] || yy >= lim[7]) blk8[r][c] = v_hl;
        }
    }
    *nz = sfx_fdct_quant_8x8_zz(&blk8[0][0], 8u, qt_out, qr_out, blk);
}

__attribute__((noinline)) static void sfx_frame_compute_strip_mcu(
    const struct sfx_jpeg_dec *d1, const struct sfx_jpeg_enc *e,
    sfx_u32 strip_idx, sfx_u32 q_scale_pct,
    sfx_s16 (*blks)[64], sfx_u64 *nzs)
{
    const sfx_u32 w = d1->width, h = d1->height;
    sfx_u32 bx = (w * 35u) / 1000u, bt = (h * 45u) / 1000u, bb = (h * 75u) / 1000u;
    if (bx < 4u) bx = 4u;
    if (bt < 4u) bt = 4u;
    if (bb < 6u) bb = 6u;
    if (bx * 4u >= w) bx = w / 8u;
    if ((bt + bb) * 2u >= h) { bt = h / 12u; bb = h / 8u; }
    const sfx_u32 hl = (w >= 1200u) ? 2u : 1u;
    const sfx_u32 ix0 = bx + hl, ix1 = (w > bx + hl) ? (w - bx - hl) : ix0;
    const sfx_u32 iy0 = bt + hl, iy1 = (h > bb + hl) ? (h - bb - hl) : iy0;

    const sfx_u32 hs = d1->comp[0].h_samp, vs = d1->comp[0].v_samp;
    const sfx_u32 mcu_rows = (d1->mcu_h == 16u) ? 1u : 2u;
    const sfx_u32 my0 = strip_idx * mcu_rows;
    const sfx_u32 bpm = hs * vs + (d1->ncomp > 1u ? 2u : 0u);
    const sfx_u16 *qt_y = d1->qt[d1->comp[0].qt_id];
    sfx_u32 bi = 0u;
    const sfx_u32 lim[8] = { bx, w - bx, bt, h - bb, ix0, ix1, iy0, iy1 };

    for (sfx_u32 mr = 0u; mr < mcu_rows; mr++) {
        sfx_u32 my = my0 + mr;
        if (my >= d1->mcus_y) break;
        sfx_u32 py0 = my * (sfx_u32)d1->mcu_h, py1 = py0 + (sfx_u32)d1->mcu_h;

        for (sfx_u32 mx = 0u; mx < d1->mcus_x; mx++, bi += bpm) {
            sfx_u32 px0 = mx * (sfx_u32)d1->mcu_w, px1 = px0 + (sfx_u32)d1->mcu_w;
            if (q_scale_pct == 100u && px0 >= ix0 && px1 <= ix1 && py0 >= iy0 && py1 <= iy1) continue;

            if (px1 <= bx || px0 >= (w - bx) || py1 <= bt || py0 >= (h - bb)) {
                sfx_u32 qy0 = e->qt_enc[0][0];
                sfx_s32 dcy = (sfx_s32)(((sfx_u64)(944u + (qy0 >> 1u)) * (sfx_u64)e->qt_recip[0][0]) >> 20);
                if (dcy > 1023) dcy = 1023;
                sfx_u32 k = 0u;
                for (; k < hs * vs; k++) { blks[bi + k][0] = (sfx_s16)dcy; nzs[bi + k] = 0ULL; }
                if (d1->ncomp > 1u) {
                    sfx_u32 qc0 = e->qt_enc[1][0];
                    sfx_s32 dcb = -(sfx_s32)(((sfx_u64)(16u + (qc0 >> 1u)) * (sfx_u64)e->qt_recip[1][0]) >> 20);
                    sfx_s32 dcr =  (sfx_s32)(((sfx_u64)(8u  + (qc0 >> 1u)) * (sfx_u64)e->qt_recip[1][0]) >> 20);
                    blks[bi + k][0]     = (sfx_s16)dcb; nzs[bi + k]     = 0ULL;
                    blks[bi + k + 1][0] = (sfx_s16)dcr; nzs[bi + k + 1] = 0ULL;
                }
                continue;
            }

            sfx_u32 k = 0u;
            for (sfx_u32 vy = 0u; vy < vs; vy++) {
                for (sfx_u32 hx = 0u; hx < hs; hx++, k++) {
                    sfx_frame_patch_blk8(blks[bi + k], &nzs[bi + k], qt_y, e->qt_enc[0], e->qt_recip[0],
                                         px0 + hx * 8u, py0 + vy * 8u, 1u, 1u, lim, 246u, 48u);
                }
            }
            if (d1->ncomp > 1u) {
                for (sfx_u32 comp = 1u; comp <= 2u; comp++, k++) {
                    sfx_frame_patch_blk8(blks[bi + k], &nzs[bi + k], d1->qt[d1->comp[comp].qt_id],
                                         e->qt_enc[1], e->qt_recip[1],
                                         px0, py0, hs, vs, lim, (comp == 1u) ? 126u : 129u, 128u);
                }
            }
        }
    }
}

__attribute__((noinline)) static void sfx_anam_filter_row(
    const sfx_u8 *p0, const sfx_u8 *p1, const sfx_u8 *p2,
    sfx_u8 *dst, sfx_u32 w, sfx_u32 w0, sfx_u32 w1, sfx_u32 w2)
{
    sfx_u32 x = 0u;
#ifdef __ARM_NEON
    uint16x4_t vw0 = vdup_n_u16((sfx_u16)w0), vw1 = vdup_n_u16((sfx_u16)w1), vw2 = vdup_n_u16((sfx_u16)w2);
    uint32x4_t v512 = vdupq_n_u32(512u);
    for (; x + 8u <= w; x += 8u) {
        uint16x8_t a = vmovl_u8(vld1_u8(p0 + x)), b = vmovl_u8(vld1_u8(p1 + x)), c = vmovl_u8(vld1_u8(p2 + x));
        uint32x4_t r0 = vmlal_u16(vmlal_u16(vmlal_u16(v512, vget_low_u16(a),  vw0), vget_low_u16(b),  vw1), vget_low_u16(c),  vw2);
        uint32x4_t r1 = vmlal_u16(vmlal_u16(vmlal_u16(v512, vget_high_u16(a), vw0), vget_high_u16(b), vw1), vget_high_u16(c), vw2);
        vst1_u8(dst + x, vmovn_u16(vcombine_u16(vshrn_n_u32(r0, 10), vshrn_n_u32(r1, 10))));
    }
#else
    for (; x < w; x++) dst[x] = (sfx_u8)((p0[x] * w0 + p1[x] * w1 + p2[x] * w2 + 512u) >> 10);
#endif
}

__attribute__((noinline)) static sfx_u32 sfx_anam_map_row(sfx_u32 yd, sfx_u32 y_top, sfx_u32 h_act, sfx_u32 height) {
    sfx_u64 num = ((sfx_u64)(yd - y_top) * 2ULL + 1ULL) * (sfx_u64)height * 128ULL;
    sfx_u32 s_fp = (sfx_u32)(num / (sfx_u64)h_act);
    if (s_fp < 128u) s_fp = 128u;
    sfx_u32 max_fp = (height - 1u) * 256u + 128u;
    if (s_fp > max_fp) s_fp = max_fp;
    return s_fp - 128u;
}

/* =========================================================================
 * Unified Single-Path Ring Pipeline (Handles 1-Thread ST AND 3-Core MT!)
 * Zero duplicate ST fallback -> saves ~5 KB + guarantees 100% bit-exactness!
 * ========================================================================= */

#define SFX_MT_RING_MAX    8u
#define SFX_MT_ANAM_MAX    16u
#define SFX_MT_MAX_WORKERS 3u

enum {
    SFX_PIPE_GRAIN = 0u,
    SFX_PIPE_DEXP  = 1u,
    SFX_PIPE_800T  = 2u,
    SFX_PIPE_ANAM  = 3u,
    SFX_PIPE_FRAME = 4u
};

struct sfx_mt_slot {
    volatile sfx_u32 dec_strip;
    volatile sfx_u32 p1_strip;
    volatile sfx_u32 enc_strip;
    volatile sfx_u32 dec_bits;
    sfx_s16 (*dct1)[64];
    sfx_s16 (*dct2)[64];
    sfx_u64  *nzs;
    sfx_u8   *pix_y;
    sfx_u8   *pix_cb;
    sfx_u8   *pix_cr;
    sfx_u16  *hal_h;
    sfx_u8    hal_any[SFX_STRIP_H];
    volatile sfx_u8 has_pixels;
};

__attribute__((noinline)) static void sfx_blend_planar_strip(
    sfx_u8 *y1, sfx_u8 *cb1, sfx_u8 *cr1,
    const sfx_u8 *y2, const sfx_u8 *cb2, const sfx_u8 *cr2,
    sfx_u32 pad_w, sfx_u32 cw, sfx_u8 ncomp, int native_422,
    int is_max_luma, const sfx_u16 inv_wsum[560])
{
    for (sfx_u32 r = 0u; r < SFX_STRIP_H; r++) {
        sfx_u32 yo = r * pad_w, co = r * cw;
        if (ncomp > 1u) {
            for (sfx_u32 cx = 0u; cx + 8u <= cw; cx += 8u) {
                sfx_u8 yc1[8], yc2[8];
                const sfx_u8 *py1 = y1 + yo + cx, *py2 = y2 + yo + cx;
                if (native_422) {
                    for (sfx_u32 k = 0u; k < 8u; k++) {
                        sfx_u32 x2 = (cx + k) * 2u;
                        yc1[k] = (sfx_u8)(((sfx_u32)y1[yo + x2] + y1[yo + x2 + 1u]) >> 1);
                        yc2[k] = (sfx_u8)(((sfx_u32)y2[yo + x2] + y2[yo + x2 + 1u]) >> 1);
                    }
                    py1 = yc1; py2 = yc2;
                }
                if (is_max_luma) sfx_max_c_row8(py2, py1, cb2 + co + cx, cb1 + co + cx, cr2 + co + cx, cr1 + co + cx, cb1 + co + cx, cr1 + co + cx);
                else             sfx_blend_c_row8(py2, py1, cb2 + co + cx, cb1 + co + cx, cr2 + co + cx, cr1 + co + cx, cb1 + co + cx, cr1 + co + cx, inv_wsum);
            }
        }
        for (sfx_u32 x = 0u; x + 8u <= pad_w; x += 8u) {
            if (is_max_luma) sfx_max_y_row8(y2 + yo + x, y1 + yo + x, y1 + yo + x);
            else             sfx_blend_y_row8(y2 + yo + x, y1 + yo + x, y1 + yo + x);
        }
    }
}

struct sfx_mt_anam_src {
    volatile sfx_u32 dec_strip;
    volatile sfx_u32 p1_strip;
    sfx_s16 (*dct)[64];
    sfx_s16 (*dct2)[64];
    sfx_u8   *pix_y;
    sfx_u8   *pix_cb;
    sfx_u8   *pix_cr;
};

struct sfx_mt_ctx {
    struct sfx_workspace *ws;
    sfx_u32 pipe_kind;
    sfx_mode_t mode;
    sfx_u32 shot_seed;
    sfx_u32 q_scale_pct;
    sfx_u32 n_strips;
    sfx_u32 out_strips;
    sfx_u32 pad_w;
    sfx_u32 c_stride;
    sfx_u32 h_stride;
    sfx_u32 dst_cap;
    sfx_u32 ring_n;
    sfx_u32 ring_mask;
    sfx_u32 anam_sn;
    sfx_u32 anam_smask;
    int     anam_shared_dct;
    int     anam_dual;       /* Wave 46: 1=full-res pre-blend (Double Exp), 2=post-blend (Live Comp) */
    int     native_422;
    int     tight_cap;
    int     compose_grain; /* Wave 24: apply composable Per-Stock Grain inside same ring pass! */
    int     has_halo;      /* Wave 33.2: 800T warm-red halation active in spatial pass */
    int     has_grain;     /* Wave 33.2: DCT grain active in spatial pass */
    sfx_u8  mist_mode;     /* Wave 33.2: 0=Off, 1=Black1/8, 2=Black1/4, 3=WhiteHDF */
    sfx_u8  color_chrome;  /* Wave 33.2: 0=Off, 1=Weak, 2=Strong */
    sfx_u32 pace1, pace2, pace3;
    sfx_u32 y_top, y_bot, h_act;

    sfx_u8  luma_lut[256];
    sfx_u8  chrm_lut[256];
    sfx_u16 inv_wsum[560];

    struct sfx_mt_slot     slots[SFX_MT_RING_MAX];
    struct sfx_mt_anam_src anam_src[SFX_MT_ANAM_MAX];

    sfx_u32 *v_acc_t[4];
    sfx_u32 *v_acc_sl[4];
    sfx_u32 *v_acc_sr[4];
    sfx_u16 *hv_row[4];
    sfx_u8  *anam_out_y[4];
    sfx_u8  *anam_out_cb[4];
    sfx_u8  *anam_out_cr[4];
    sfx_u8  *anam_d2_y[4];
    sfx_u8  *anam_d2_cb[4];
    sfx_u8  *anam_d2_cr[4];

    volatile sfx_u32 n_threads;
    volatile sfx_u32 abort_flag;
    volatile sfx_u32 err_code;
    volatile sfx_u32 wake_seq;
    volatile sfx_u32 dec1_lock;
    volatile sfx_u32 next_dec1;
    volatile sfx_u32 dec2_lock;
    volatile sfx_u32 next_dec2;
    volatile sfx_u32 next_p1;
    volatile sfx_u32 next_p2;
    volatile sfx_u32 enc_lock;
    volatile sfx_u32 next_enc;
};

struct sfx_worker_arg {
    struct sfx_mt_ctx *ctx;
    sfx_u32 wid;
};

__attribute__((noinline)) static int sfx_try_acq(volatile sfx_u32 *lk) {
    sfx_u32 exp = 0u;
    return __atomic_compare_exchange_n(lk, &exp, 1u, 0, __ATOMIC_ACQUIRE, __ATOMIC_RELAXED);
}
static inline void sfx_rel(volatile sfx_u32 *lk) {
    __atomic_store_n(lk, 0u, __ATOMIC_RELEASE);
}
__attribute__((noinline)) static void sfx_mt_wake(struct sfx_mt_ctx *c) {
    if (__atomic_load_n(&c->n_threads, __ATOMIC_RELAXED) <= 1u) return;
    __atomic_fetch_add(&c->wake_seq, 1u, __ATOMIC_ACQ_REL);
    if (c->ws->mt.wake_u32) c->ws->mt.wake_u32(&c->wake_seq, c->ws->mt.ctx);
}
__attribute__((noinline)) static void sfx_mt_fail(struct sfx_mt_ctx *c, sfx_err_t er) {
    sfx_u32 exp = (sfx_u32)SFX_OK;
    __atomic_compare_exchange_n(&c->err_code, &exp, (sfx_u32)er, 0, __ATOMIC_ACQ_REL, __ATOMIC_RELAXED);
    __atomic_store_n(&c->abort_flag, 1u, __ATOMIC_RELEASE);
    sfx_mt_wake(c);
}

__attribute__((noinline)) static void sfx_anam_strip_bounds(const struct sfx_mt_ctx *c, sfx_u32 os,
                                  int *is_matte, sfx_u32 *need_lo, sfx_u32 *need_hi) {
    sfx_u32 y0 = os * SFX_STRIP_H, y1 = y0 + SFX_STRIP_H - 1u;
    sfx_u32 h  = c->ws->dec1.height;
    if (y0 >= h) y0 = h - 1u;
    if (y1 >= h) y1 = h - 1u;
    if (y1 < c->y_top || y0 >= c->y_bot) {
        *is_matte = 1;
        *need_lo = (y1 < c->y_top) ? 0u : c->n_strips;
        *need_hi = *need_lo;
        return;
    }
    *is_matte = 0;
    sfx_u32 ya = (y0 < c->y_top) ? c->y_top : y0;
    sfx_u32 yb = (y1 >= c->y_bot) ? (c->y_bot - 1u) : y1;
    sfx_u32 r0_lo = sfx_anam_map_row(ya, c->y_top, c->h_act, h) >> 8;
    sfx_u32 r0_hi = sfx_anam_map_row(yb, c->y_top, c->h_act, h) >> 8;
    sfx_u32 r2_hi = (r0_hi + 2u < h) ? (r0_hi + 2u) : (h - 1u);
    *need_lo = r0_lo / SFX_STRIP_H;
    *need_hi = r2_hi / SFX_STRIP_H;
    if (*need_hi >= c->n_strips) *need_hi = c->n_strips - 1u;
}

__attribute__((noinline)) static void sfx_compose_grain_if(
    struct sfx_mt_ctx *c, sfx_u32 strip_idx, sfx_s16 (*dct)[64], sfx_u64 *nzs)
{
    if (c->compose_grain) {
        sfx_dct_grain_strip(&c->ws->dec1, &c->ws->enc, strip_idx, &c->ws->grain,
                            c->q_scale_pct, 1, c->luma_lut, c->chrm_lut,
                            (c->ws->grain.c_zz_cnt > 0u) ? 1 : 0, dct, nzs);
    }
}

__attribute__((noinline)) static void sfx_anam_render_strip(
    struct sfx_mt_ctx *c, sfx_u32 os, sfx_u8 *oy, sfx_u8 *ob, sfx_u8 *or_)
{
    const sfx_u32 h = c->ws->dec1.height, cw = c->c_stride, pw = c->pad_w, asmask = c->anam_smask;
    for (sfx_u32 r = 0u; r < SFX_STRIP_H; r++) {
        sfx_u32 yd = os * SFX_STRIP_H + r;
        if (yd >= h) yd = h - 1u;
        if (yd < c->y_top || yd >= c->y_bot) {
            sfx_memset_u8(oy + r * pw, 0u, pw);
            sfx_memset_u8(ob + r * cw, 128u, cw);
            sfx_memset_u8(or_ + r * cw, 128u, cw);
            continue;
        }
        sfx_u32 s_fp = sfx_anam_map_row(yd, c->y_top, c->h_act, h);
        sfx_u32 r0 = s_fp >> 8, frac = s_fp & 0xFFu;
        sfx_u32 r1 = (r0 + 1u < h) ? (r0 + 1u) : r0;
        sfx_u32 r2 = (r0 + 2u < h) ? (r0 + 2u) : r1;
        const struct sfx_mt_anam_src *s0 = &c->anam_src[(r0 / SFX_STRIP_H) & asmask];
        const struct sfx_mt_anam_src *s1 = &c->anam_src[(r1 / SFX_STRIP_H) & asmask];
        const struct sfx_mt_anam_src *s2 = &c->anam_src[(r2 / SFX_STRIP_H) & asmask];
        sfx_u32 i0 = r0 % SFX_STRIP_H, i1 = r1 % SFX_STRIP_H, i2 = r2 % SFX_STRIP_H;
        sfx_u32 w0 = (256u - frac) * 3u, w1 = 256u + frac * 2u, w2 = frac;
        sfx_anam_filter_row(s0->pix_y  + i0 * pw, s1->pix_y  + i1 * pw, s2->pix_y  + i2 * pw, oy  + r * pw, pw, w0, w1, w2);
        sfx_anam_filter_row(s0->pix_cb + i0 * cw, s1->pix_cb + i1 * cw, s2->pix_cb + i2 * cw, ob  + r * cw, cw, w0, w1, w2);
        sfx_anam_filter_row(s0->pix_cr + i0 * cw, s1->pix_cr + i1 * cw, s2->pix_cr + i2 * cw, or_ + r * cw, cw, w0, w1, w2);
    }
}

__attribute__((noinline)) static sfx_u32 sfx_anam_win_hi(const struct sfx_mt_ctx *c, sfx_u32 es) {
    int matte = 0; sfx_u32 nl = c->n_strips, nh = 0u;
    if (es < c->out_strips) sfx_anam_strip_bounds(c, es, &matte, &nl, &nh);
    sfx_u32 p1_lim = __atomic_load_n(&c->next_p1, __ATOMIC_ACQUIRE) + (c->anam_shared_dct ? 1u : (c->anam_sn - 1u));
    sfx_u32 win_hi = nl + (c->anam_shared_dct ? c->anam_sn : (c->anam_sn - 2u));
    return (p1_lim < win_hi) ? p1_lim : win_hi;
}

__attribute__((noinline)) static int sfx_mt_try_enc(struct sfx_mt_ctx *c, sfx_u32 es) {
    int is_anam = (c->pipe_kind == SFX_PIPE_ANAM);
    int matte = 0; sfx_u32 nl = 0u, nh = 0u;
    if (is_anam) sfx_anam_strip_bounds(c, es, &matte, &nl, &nh);
    struct sfx_mt_slot *sl = &c->slots[es & c->ring_mask];
    if ((!matte && __atomic_load_n(&sl->enc_strip, __ATOMIC_ACQUIRE) != es) || !sfx_try_acq(&c->enc_lock))
        return 0;
    int did = 0;
    es = __atomic_load_n(&c->next_enc, __ATOMIC_ACQUIRE);
    if (es < c->out_strips && !__atomic_load_n(&c->abort_flag, __ATOMIC_ACQUIRE)) {
        if (is_anam) sfx_anam_strip_bounds(c, es, &matte, &nl, &nh);
        sl = &c->slots[es & c->ring_mask];
        if (matte || __atomic_load_n(&sl->enc_strip, __ATOMIC_ACQUIRE) == es) {
            sfx_err_t er = matte ? sfx_encode_matte_strip(&c->ws->enc, &c->ws->dec1, es)
                                 : sfx_encode_strip_dct(&c->ws->enc, &c->ws->dec1, es, (const sfx_s16 (*)[64])sl->dct1, sl->nzs);
            if (!is_anam && er == SFX_OK && c->tight_cap) {
                sfx_u64 pos = (sfx_u64)c->ws->enc.pos * 100ULL, cap = (sfx_u64)c->dst_cap;
                if ((es == c->pace1 && pos > cap * 17ULL) || (es == c->pace2 && pos > cap * 30ULL) ||
                    (es == c->pace3 && pos > cap * 55ULL)) er = SFX_ERR_OUT_OVERFLOW;
            }
            if (er != SFX_OK) sfx_mt_fail(c, er);
            else {
                if (!matte) __atomic_store_n(&sl->dec_bits, 0u, __ATOMIC_RELEASE);
                __atomic_store_n(&c->next_enc, es + 1u, __ATOMIC_RELEASE);
                sfx_mt_wake(c);
            }
            did = 1;
        }
    }
    sfx_rel(&c->enc_lock);
    return did;
}

__attribute__((noinline)) static int sfx_mt_try_dec(struct sfx_mt_ctx *c, sfx_u32 es) {
    struct sfx_workspace *ws = c->ws;
    sfx_u32 pk = c->pipe_kind, rn = c->ring_n, rmask = c->ring_mask;
    sfx_u32 dec_win = (pk == SFX_PIPE_800T) ? (rn - 2u) : rn;
    sfx_u32 d1s = __atomic_load_n(&c->next_dec1, __ATOMIC_ACQUIRE);
    sfx_u32 lim1 = (pk == SFX_PIPE_ANAM) ? sfx_anam_win_hi(c, es) : (es + dec_win);
    if (d1s < c->n_strips && d1s < lim1 && sfx_try_acq(&c->dec1_lock)) {
        int did = 0;
        d1s = __atomic_load_n(&c->next_dec1, __ATOMIC_ACQUIRE);
        es  = __atomic_load_n(&c->next_enc, __ATOMIC_ACQUIRE);
        lim1 = (pk == SFX_PIPE_ANAM) ? sfx_anam_win_hi(c, es) : (es + dec_win);
        if (d1s < c->n_strips && d1s < lim1 && !__atomic_load_n(&c->abort_flag, __ATOMIC_ACQUIRE)) {
            sfx_err_t er;
            if (pk == SFX_PIPE_ANAM) {
                struct sfx_mt_anam_src *as = &c->anam_src[d1s & c->anam_smask];
                er = sfx_decode_strip_dct(&ws->dec1, d1s, as->dct, (sfx_u64 *)0, 0);
                if (er == SFX_OK && c->anam_dual == 1) er = sfx_decode_strip_dct(&ws->dec2, d1s, as->dct2, (sfx_u64 *)0, 0);
                if (er == SFX_OK) __atomic_store_n(&as->dec_strip, d1s, __ATOMIC_RELEASE);
            } else {
                struct sfx_mt_slot *sl = &c->slots[d1s & rmask];
                int all_zz = (pk != SFX_PIPE_DEXP);
                er = sfx_decode_strip_dct(&ws->dec1, d1s, sl->dct1, all_zz ? sl->nzs : (sfx_u64 *)0, all_zz);
                if (er == SFX_OK) {
                    if (pk == SFX_PIPE_DEXP) {
                        if ((__atomic_fetch_or(&sl->dec_bits, 1u, __ATOMIC_ACQ_REL) | 1u) == 3u)
                            __atomic_store_n(&sl->dec_strip, d1s, __ATOMIC_RELEASE);
                    } else __atomic_store_n(&sl->dec_strip, d1s, __ATOMIC_RELEASE);
                }
            }
            if (er != SFX_OK) sfx_mt_fail(c, er);
            else { __atomic_store_n(&c->next_dec1, d1s + 1u, __ATOMIC_RELEASE); sfx_mt_wake(c); }
            did = 1;
        }
        sfx_rel(&c->dec1_lock);
        if (did) return 1;
    }
    if (pk == SFX_PIPE_DEXP || (pk == SFX_PIPE_ANAM && c->anam_dual == 2)) {
        sfx_u32 max_d2 = (pk == SFX_PIPE_ANAM) ? c->out_strips : c->n_strips;
        sfx_u32 d2s = __atomic_load_n(&c->next_dec2, __ATOMIC_ACQUIRE);
        if (d2s < max_d2 && d2s < es + dec_win && sfx_try_acq(&c->dec2_lock)) {
            int did = 0;
            d2s = __atomic_load_n(&c->next_dec2, __ATOMIC_ACQUIRE);
            es  = __atomic_load_n(&c->next_enc, __ATOMIC_ACQUIRE);
            if (d2s < max_d2 && d2s < es + dec_win && !__atomic_load_n(&c->abort_flag, __ATOMIC_ACQUIRE)) {
                struct sfx_mt_slot *sl = &c->slots[d2s & rmask];
                sfx_err_t er = sfx_decode_strip_dct(&ws->dec2, d2s, sl->dct2, (sfx_u64 *)0, 0);
                if (er != SFX_OK) sfx_mt_fail(c, er);
                else {
                    if (pk == SFX_PIPE_DEXP) {
                        if ((__atomic_fetch_or(&sl->dec_bits, 2u, __ATOMIC_ACQ_REL) | 2u) == 3u)
                            __atomic_store_n(&sl->dec_strip, d2s, __ATOMIC_RELEASE);
                    } else __atomic_store_n(&sl->dec_bits, 2u, __ATOMIC_RELEASE);
                    __atomic_store_n(&c->next_dec2, d2s + 1u, __ATOMIC_RELEASE);
                    sfx_mt_wake(c);
                }
                did = 1;
            }
            sfx_rel(&c->dec2_lock);
            if (did) return 1;
        }
    }
    return 0;
}

__attribute__((noinline)) static int sfx_mt_try_p2(struct sfx_mt_ctx *c, sfx_u32 wid, sfx_u32 es) {
    struct sfx_workspace *ws = c->ws;
    sfx_u32 rmask = c->ring_mask;
    if (c->pipe_kind == SFX_PIPE_800T) {
        sfx_u32 p2 = __atomic_load_n(&c->next_p2, __ATOMIC_ACQUIRE);
        if (p2 >= c->n_strips) return 0;
        int ok = (__atomic_load_n(&c->slots[p2 & rmask].p1_strip, __ATOMIC_ACQUIRE) == p2) &&
                 (p2 == 0u || __atomic_load_n(&c->slots[(p2 - 1u) & rmask].p1_strip, __ATOMIC_ACQUIRE) == p2 - 1u) &&
                 (p2 + 1u >= c->n_strips || __atomic_load_n(&c->slots[(p2 + 1u) & rmask].p1_strip, __ATOMIC_ACQUIRE) == p2 + 1u);
        if (!ok || !__atomic_compare_exchange_n(&c->next_p2, &p2, p2 + 1u, 0, __ATOMIC_ACQ_REL, __ATOMIC_RELAXED)) return 0;
        struct sfx_mt_slot *sc = &c->slots[p2 & rmask];
        struct sfx_mt_slot *sp = (p2 == 0u) ? sc : &c->slots[(p2 - 1u) & rmask];
        struct sfx_mt_slot *sn = (p2 + 1u < c->n_strips) ? &c->slots[(p2 + 1u) & rmask] : sc;
        sfx_800t_p2_strip(&ws->dec1, &ws->enc, p2, &ws->grain, c->q_scale_pct,
                          c->luma_lut, c->chrm_lut, sc->dct1, sc->nzs, sc->has_pixels,
                          sc->pix_y, c->pad_w, sc->pix_cb, sc->pix_cr, c->c_stride, c->native_422,
                          sp->hal_h, sp->hal_any, sc->hal_h, sc->hal_any, sn->hal_h, sn->hal_any, c->h_stride,
                          c->v_acc_t[wid], c->v_acc_sl[wid], c->v_acc_sr[wid], c->hv_row[wid], c->pad_w,
                          c->has_halo, c->mist_mode, c->color_chrome, c->has_grain);
        __atomic_store_n(&sc->enc_strip, p2, __ATOMIC_RELEASE);
        sfx_mt_wake(c);
        return 1;
    }
    if (c->pipe_kind != SFX_PIPE_ANAM) return 0;
    sfx_u32 os = __atomic_load_n(&c->next_p2, __ATOMIC_ACQUIRE);
    if (os < es) return __atomic_compare_exchange_n(&c->next_p2, &os, es, 0, __ATOMIC_ACQ_REL, __ATOMIC_RELAXED);
    if (os >= c->out_strips || os >= es + c->ring_n) return 0;
    int matte = 0; sfx_u32 nl = 0u, nh = 0u;
    sfx_anam_strip_bounds(c, os, &matte, &nl, &nh);
    if (matte) return __atomic_compare_exchange_n(&c->next_p2, &os, os + 1u, 0, __ATOMIC_ACQ_REL, __ATOMIC_RELAXED);
    struct sfx_mt_slot *osl = &c->slots[os & rmask];
    if (c->anam_dual == 2 && __atomic_load_n(&osl->dec_bits, __ATOMIC_ACQUIRE) != 2u) return 0;
    for (sfx_u32 s = nl; s <= nh; s++)
        if (__atomic_load_n(&c->anam_src[s & c->anam_smask].p1_strip, __ATOMIC_ACQUIRE) != s) return 0;
    if (!__atomic_compare_exchange_n(&c->next_p2, &os, os + 1u, 0, __ATOMIC_ACQ_REL, __ATOMIC_RELAXED)) return 0;
    sfx_u8 *oy = c->anam_out_y[wid], *ob = c->anam_out_cb[wid], *or_ = c->anam_out_cr[wid];
    sfx_u32 cw = c->c_stride;
    sfx_anam_render_strip(c, os, oy, ob, or_);
    if (c->anam_dual == 2) {
        sfx_idct_strip_common(&ws->dec2, os, (const sfx_s16 (*)[64])osl->dct2, (const sfx_u64 *)0,
                              c->anam_d2_y[wid], c->pad_w, c->anam_d2_cb[wid], c->anam_d2_cr[wid], cw, c->native_422);
        sfx_blend_planar_strip(oy, ob, or_, c->anam_d2_y[wid], c->anam_d2_cb[wid], c->anam_d2_cr[wid],
                               c->pad_w, cw, ws->dec1.ncomp, c->native_422, (c->mode == SFX_MODE_LIVE_COMP) ? 1 : 0, c->inv_wsum);
    }
    if (c->color_chrome != 0u)
        sfx_apply_color_chrome_strip(oy, c->pad_w, ob, or_, cw, c->native_422, c->pad_w, ws->dec1.ncomp, c->color_chrome);
    sfx_fdct_strip_common(&ws->enc, &ws->dec1, os, oy, c->pad_w, ob, or_, cw, c->native_422, osl->dct1, osl->nzs);
    sfx_compose_grain_if(c, os, osl->dct1, osl->nzs);
    __atomic_store_n(&osl->enc_strip, os, __ATOMIC_RELEASE);
    sfx_mt_wake(c);
    return 1;
}

__attribute__((noinline)) static int sfx_mt_try_p1(struct sfx_mt_ctx *c, sfx_u32 wid) {
    struct sfx_workspace *ws = c->ws;
    sfx_u32 p1 = __atomic_load_n(&c->next_p1, __ATOMIC_ACQUIRE);
    if (p1 >= c->n_strips) return 0;
    if (c->pipe_kind == SFX_PIPE_ANAM) {
        struct sfx_mt_anam_src *as = &c->anam_src[p1 & c->anam_smask];
        if (__atomic_load_n(&as->dec_strip, __ATOMIC_ACQUIRE) != p1 ||
            !__atomic_compare_exchange_n(&c->next_p1, &p1, p1 + 1u, 0, __ATOMIC_ACQ_REL, __ATOMIC_RELAXED)) return 0;
        sfx_idct_strip_common(&ws->dec1, p1, (const sfx_s16 (*)[64])as->dct, (const sfx_u64 *)0,
                              as->pix_y, c->pad_w, as->pix_cb, as->pix_cr, c->c_stride, c->native_422);
        if (c->anam_dual == 1) {
            sfx_idct_strip_common(&ws->dec2, p1, (const sfx_s16 (*)[64])as->dct2, (const sfx_u64 *)0,
                                  c->anam_out_y[wid], c->pad_w, c->anam_out_cb[wid], c->anam_out_cr[wid], c->c_stride, c->native_422);
            sfx_blend_planar_strip(as->pix_y, as->pix_cb, as->pix_cr,
                                   c->anam_out_y[wid], c->anam_out_cb[wid], c->anam_out_cr[wid],
                                   c->pad_w, c->c_stride, ws->dec1.ncomp, c->native_422,
                                   (c->mode == SFX_MODE_LIVE_COMP) ? 1 : 0, c->inv_wsum);
        }
        __atomic_store_n(&as->p1_strip, p1, __ATOMIC_RELEASE);
        sfx_mt_wake(c);
        return 1;
    }
    struct sfx_mt_slot *sl = &c->slots[p1 & c->ring_mask];
    if (__atomic_load_n(&sl->dec_strip, __ATOMIC_ACQUIRE) != p1 ||
        !__atomic_compare_exchange_n(&c->next_p1, &p1, p1 + 1u, 0, __ATOMIC_ACQ_REL, __ATOMIC_RELAXED)) return 0;
    if (c->pipe_kind == SFX_PIPE_GRAIN) {
        sfx_dct_grain_strip(&ws->dec1, &ws->enc, p1, &ws->grain, c->q_scale_pct, 0,
                            c->luma_lut, c->chrm_lut, 0, sl->dct1, sl->nzs);
    } else if (c->pipe_kind == SFX_PIPE_FRAME) {
        sfx_frame_compute_strip_mcu(&ws->dec1, &ws->enc, p1, c->q_scale_pct, sl->dct1, sl->nzs);
        sfx_compose_grain_if(c, p1, sl->dct1, sl->nzs);
    } else if (c->pipe_kind == SFX_PIPE_DEXP) {
        sfx_dexp_compute_strip_mcu(&ws->dec2, &ws->dec1, &ws->enc, p1, c->inv_wsum,
                                   (c->mode == SFX_MODE_LIVE_COMP) ? 1 : 0,
                                   sl->dct1, (const sfx_s16 (*)[64])sl->dct2, sl->nzs);
        sfx_compose_grain_if(c, p1, sl->dct1, sl->nzs);
    } else {
        sfx_800t_p1_strip(&ws->dec1, p1, (const sfx_s16 (*)[64])sl->dct1, sl->nzs,
                          sl->pix_y, c->pad_w, sl->pix_cb, sl->pix_cr, c->c_stride, c->native_422,
                          sl->hal_h, c->h_stride, sl->hal_any, &sl->has_pixels,
                          c->has_halo, c->mist_mode);
        __atomic_store_n(&sl->p1_strip, p1, __ATOMIC_RELEASE);
        sfx_mt_wake(c);
        return 1;
    }
    __atomic_store_n(&sl->enc_strip, p1, __ATOMIC_RELEASE);
    sfx_mt_wake(c);
    return 1;
}

static void sfx_mt_worker_loop(struct sfx_mt_ctx *c, sfx_u32 wid) {
    struct sfx_workspace *ws = c->ws;
    sfx_u32 idle_spins = 0u;
    while (!__atomic_load_n(&c->abort_flag, __ATOMIC_ACQUIRE)) {
        sfx_u32 seq_before = __atomic_load_n(&c->wake_seq, __ATOMIC_ACQUIRE);
        sfx_u32 es = __atomic_load_n(&c->next_enc, __ATOMIC_ACQUIRE);
        if (es >= c->out_strips) break;
        if (sfx_mt_try_enc(c, es) || sfx_mt_try_dec(c, es) ||
            sfx_mt_try_p2(c, wid, es) || sfx_mt_try_p1(c, wid)) {
            idle_spins = 0u;
            continue;
        }
        if (idle_spins < 64u || __atomic_load_n(&c->n_threads, __ATOMIC_ACQUIRE) <= 1u) {
            idle_spins++;
            sfx_cpu_relax();
        } else {
            if (__atomic_load_n(&c->abort_flag, __ATOMIC_ACQUIRE) ||
                __atomic_load_n(&c->next_enc, __ATOMIC_ACQUIRE) >= c->out_strips) break;
            if (ws->mt.wait_u32) ws->mt.wait_u32(&c->wake_seq, seq_before, ws->mt.ctx);
            else sfx_cpu_relax();
            idle_spins = 0u;
        }
    }
}

void *sfx_worker_trampoline(void *arg) {
    struct sfx_worker_arg *wa = (struct sfx_worker_arg *)arg;
    if (wa && wa->ctx) sfx_mt_worker_loop(wa->ctx, wa->wid);
    return (void *)0;
}

static inline sfx_u64 sfx_align64(sfx_u64 v) { return (v + 63ULL) & ~63ULL; }

__attribute__((noinline)) static sfx_u64 sfx_calc_pipe_bytes(sfx_u32 pipe_kind, sfx_u32 rn, sfx_u32 asn, sfx_u32 n_scr,
                                   int anam_shared_dct, int anam_dual, sfx_u64 sz_dct, sfx_u64 sz_dct2,
                                   sfx_u64 sz_nzs, sfx_u64 sz_py, sfx_u64 sz_pc, sfx_u64 sz_hal,
                                   sfx_u64 sz_vacc, sfx_u64 sz_hvr) {
    sfx_u64 need = sfx_align64((sfx_u64)sizeof(struct sfx_mt_ctx));
    need += (sfx_u64)rn * (sz_dct + sz_nzs);
    if (pipe_kind == SFX_PIPE_DEXP || (pipe_kind == SFX_PIPE_ANAM && anam_dual == 2)) {
        need += (sfx_u64)rn * sz_dct2;
    }
    if (pipe_kind == SFX_PIPE_800T) {
        need += (sfx_u64)rn * (sz_py + 2ULL * sz_pc + sz_hal);
        need += (sfx_u64)n_scr * (3ULL * sz_vacc + sz_hvr);
    } else if (pipe_kind == SFX_PIPE_ANAM) {
        need += (sfx_u64)asn * (sz_py + 2ULL * sz_pc) + (anam_shared_dct ? sz_dct : ((sfx_u64)asn * sz_dct));
        if (anam_dual == 1) need += (anam_shared_dct ? sz_dct2 : ((sfx_u64)asn * sz_dct2));
        need += (sfx_u64)n_scr * (sz_py + 2ULL * sz_pc) * ((anam_dual == 2) ? 2ULL : 1ULL);
    }
    return need;
}

__attribute__((noinline)) static sfx_err_t sfx_run_unified_pipeline(
    struct sfx_workspace *ws, sfx_u32 pipe_kind, sfx_mode_t mode,
    sfx_u32 shot_seed, sfx_u32 q_scale_pct, sfx_u32 dst_cap, sfx_u32 src_len,
    sfx_u32 y_top, sfx_u32 y_bot, sfx_u32 h_act, sfx_u16 out_h, int anam_dual, int want_mt)
{
    const struct sfx_jpeg_dec *d = &ws->dec1;
    sfx_u32 pad_w = d->mcus_x * (sfx_u32)d->mcu_w;
    sfx_u32 n_strips   = (d->height + SFX_STRIP_H - 1u) / SFX_STRIP_H;
    sfx_u32 out_strips = (out_h + SFX_STRIP_H - 1u) / SFX_STRIP_H;
    int native_422 = sfx_is_native_422(d) && (anam_dual == 0 || sfx_is_native_422(&ws->dec2));
    sfx_u32 c_stride = native_422 ? (pad_w >> 1) : pad_w;
    sfx_u32 h_stride = (((d->width + 1u) >> 1) + 7u) & ~7u;
    sfx_u32 mcu_rows = (d->mcu_h == 16u) ? 1u : 2u;
    sfx_u32 blks_per_mcu = (sfx_u32)d->comp[0].h_samp * (sfx_u32)d->comp[0].v_samp + (d->ncomp > 1u ? 2u : 0u);
    sfx_u32 strip_blks = mcu_rows * d->mcus_x * blks_per_mcu;
    sfx_u32 strip_blks2 = strip_blks;
    if (anam_dual != 0) {
        const struct sfx_jpeg_dec *d2 = &ws->dec2;
        sfx_u32 mr2 = (d2->mcu_h == 16u) ? 1u : 2u;
        sfx_u32 bpm2 = (sfx_u32)d2->comp[0].h_samp * (sfx_u32)d2->comp[0].v_samp + (d2->ncomp > 1u ? 2u : 0u);
        strip_blks2 = mr2 * d2->mcus_x * bpm2;
    }

    sfx_u64 sz_dct  = sfx_align64((sfx_u64)strip_blks  * 64ULL * 2ULL);
    sfx_u64 sz_dct2 = sfx_align64((sfx_u64)strip_blks2 * 64ULL * 2ULL);
    sfx_u64 sz_nzs  = sfx_align64((sfx_u64)strip_blks  * 8ULL);
    sfx_u64 sz_py   = sfx_align64((sfx_u64)SFX_STRIP_H * (sfx_u64)pad_w);
    sfx_u64 sz_pc   = sfx_align64((sfx_u64)SFX_STRIP_H * (sfx_u64)c_stride);
    sfx_u64 sz_hal  = sfx_align64((sfx_u64)SFX_STRIP_H * (sfx_u64)h_stride * 2ULL);
    sfx_u64 sz_vacc = sfx_align64((sfx_u64)h_stride * 4ULL);
    sfx_u64 sz_hvr  = sfx_align64((sfx_u64)h_stride * 2ULL);

    sfx_u32 rn = 1u, asn = 4u, n_scr = 1u;
    int anam_shared_dct = 1;
    sfx_u64 ring_cap = 0ULL;
    sfx_u8 *mem = (sfx_u8 *)0;
    int use_mt = 0;

    if (want_mt && ws->mt.spawn && ws->mt.join && ws->mt.alloc && ws->mt.free_fn) {
        sfx_u64 need_mt = sfx_calc_pipe_bytes(pipe_kind, 8u, 16u, 4u, 0, anam_dual,
                                              sz_dct, sz_dct2, sz_nzs, sz_py, sz_pc, sz_hal, sz_vacc, sz_hvr);
        mem = (sfx_u8 *)ws->mt.alloc(need_mt, &ring_cap, ws->mt.ctx);
        if (mem) {
            rn = 8u; asn = 16u; n_scr = 4u; anam_shared_dct = 0; use_mt = 1;
        }
    }

    if (!mem) {
        /* Single-threaded zero-alloc inline mode using ws->st_pool! */
        rn = (pipe_kind == SFX_PIPE_800T) ? 4u : 1u;
        asn = (d->width <= 2048u) ? 8u : 4u; n_scr = 1u; anam_shared_dct = 1;
        sfx_u64 need_st = sfx_calc_pipe_bytes(pipe_kind, rn, asn, n_scr, anam_shared_dct, anam_dual,
                                              sz_dct, sz_dct2, sz_nzs, sz_py, sz_pc, sz_hal, sz_vacc, sz_hvr);
        if (need_st <= (sfx_u64)SFX_ST_POOL_BYTES) {
            mem = ws->st_pool;
        } else if (ws->mt.alloc && ws->mt.free_fn) {
            mem = (sfx_u8 *)ws->mt.alloc(need_st, &ring_cap, ws->mt.ctx);
        }
        if (!mem) return SFX_ERR_MMAP_WS;
    }

    struct sfx_mt_ctx *ctx = (struct sfx_mt_ctx *)(void *)mem;
    sfx_memzero(ctx, (sfx_u32)sizeof(*ctx));
    ctx->ws = ws; ctx->pipe_kind = pipe_kind; ctx->mode = mode;
    ctx->shot_seed = shot_seed; ctx->q_scale_pct = q_scale_pct;
    ctx->n_strips = n_strips; ctx->out_strips = out_strips; ctx->pad_w = pad_w;
    ctx->c_stride = c_stride; ctx->h_stride = h_stride; ctx->dst_cap = dst_cap;
    ctx->ring_n = rn; ctx->ring_mask = rn - 1u;
    ctx->anam_sn = asn; ctx->anam_smask = asn - 1u;
    ctx->anam_shared_dct = anam_shared_dct;
    ctx->anam_dual = anam_dual;
    ctx->native_422 = native_422;
    ctx->y_top = y_top; ctx->y_bot = y_bot; ctx->h_act = h_act;
    ctx->mist_mode     = (ws->mist_mode < (sfx_u8)SFX_MIST_COUNT) ? ws->mist_mode : 0u;
    ctx->color_chrome  = (ws->color_chrome < (sfx_u8)SFX_CHROME_COUNT) ? ws->color_chrome : 0u;
    ctx->has_halo      = (mode == SFX_MODE_GRAIN_800T ||
                          (ws->grain_level >= 1u && ws->grain_level <= 9u && ws->grain_halation != 0u));
    ctx->has_grain     = (mode == SFX_MODE_GRAIN_FINE || mode == SFX_MODE_GRAIN_CLASSIC ||
                          mode == SFX_MODE_GRAIN_800T || (ws->grain_level >= 1u && ws->grain_level <= 9u));
    ctx->compose_grain = (ctx->has_grain && pipe_kind != SFX_PIPE_GRAIN && pipe_kind != SFX_PIPE_800T);
    ctx->tight_cap = ((pipe_kind == SFX_PIPE_GRAIN || ctx->has_grain || ctx->compose_grain) &&
                      q_scale_pct == 100u && n_strips >= 32u &&
                      (sfx_u64)dst_cap < (sfx_u64)src_len * 3ULL);
    ctx->pace1 = out_strips >> 3; ctx->pace2 = out_strips >> 2; ctx->pace3 = out_strips >> 1;

    if (ctx->has_grain || ctx->compose_grain) {
        sfx_build_amp_luts(mode, ws->grain_level, ws->grain_halation, ctx->luma_lut, ctx->chrm_lut);
    }
    if (pipe_kind == SFX_PIPE_DEXP || anam_dual != 0) {
        for (sfx_u32 k = 48u; k < 560u; k++) ctx->inv_wsum[k] = (sfx_u16)((65536u + (k - 1u)) / k);
    }

    sfx_u8 *cur = mem + sfx_align64((sfx_u64)sizeof(struct sfx_mt_ctx));
    for (sfx_u32 i = 0u; i < rn; i++) {
        struct sfx_mt_slot *sl = &ctx->slots[i];
        sl->dec_strip = sl->p1_strip = sl->enc_strip = 0xFFFFFFFFu;
        sl->dct1 = (sfx_s16 (*)[64])(void *)cur; cur += sz_dct;
        sl->nzs  = (sfx_u64 *)(void *)cur;       cur += sz_nzs;
        if (pipe_kind == SFX_PIPE_DEXP || (pipe_kind == SFX_PIPE_ANAM && anam_dual == 2)) {
            sl->dct2 = (sfx_s16 (*)[64])(void *)cur; cur += sz_dct2;
        } else if (pipe_kind == SFX_PIPE_800T) {
            sl->pix_y  = cur; cur += sz_py;
            sl->pix_cb = cur; cur += sz_pc;
            sl->pix_cr = cur; cur += sz_pc;
            sl->hal_h  = (sfx_u16 *)(void *)cur; cur += sz_hal;
            if (!use_mt) sfx_memzero(sl->hal_h, (sfx_u32)sz_hal);
        }
    }
    if (pipe_kind == SFX_PIPE_800T) {
        for (sfx_u32 w = 0u; w < n_scr; w++) {
            ctx->v_acc_t[w]  = (sfx_u32 *)(void *)cur; cur += sz_vacc;
            ctx->v_acc_sl[w] = (sfx_u32 *)(void *)cur; cur += sz_vacc;
            ctx->v_acc_sr[w] = (sfx_u32 *)(void *)cur; cur += sz_vacc;
            ctx->hv_row[w]   = (sfx_u16 *)(void *)cur; cur += sz_hvr;
        }
    } else if (pipe_kind == SFX_PIPE_ANAM) {
        sfx_s16 (*sd1)[64] = (sfx_s16 (*)[64])0, (*sd2)[64] = (sfx_s16 (*)[64])0;
        if (anam_shared_dct) {
            sd1 = (sfx_s16 (*)[64])(void *)cur; cur += sz_dct;
            if (anam_dual == 1) { sd2 = (sfx_s16 (*)[64])(void *)cur; cur += sz_dct2; }
        }
        for (sfx_u32 i = 0u; i < asn; i++) {
            struct sfx_mt_anam_src *as = &ctx->anam_src[i];
            as->dec_strip = as->p1_strip = 0xFFFFFFFFu;
            if (anam_shared_dct) { as->dct = sd1; as->dct2 = sd2; }
            else {
                as->dct = (sfx_s16 (*)[64])(void *)cur; cur += sz_dct;
                if (anam_dual == 1) { as->dct2 = (sfx_s16 (*)[64])(void *)cur; cur += sz_dct2; }
            }
            as->pix_y  = cur; cur += sz_py;
            as->pix_cb = cur; cur += sz_pc;
            as->pix_cr = cur; cur += sz_pc;
        }
        for (sfx_u32 w = 0u; w < n_scr; w++) {
            ctx->anam_out_y[w]  = cur; cur += sz_py;
            ctx->anam_out_cb[w] = cur; cur += sz_pc;
            ctx->anam_out_cr[w] = cur; cur += sz_pc;
            if (anam_dual == 2) {
                ctx->anam_d2_y[w]  = cur; cur += sz_py;
                ctx->anam_d2_cb[w] = cur; cur += sz_pc;
                ctx->anam_d2_cr[w] = cur; cur += sz_pc;
            }
        }
    }

    sfx_u64 tids[SFX_MT_MAX_WORKERS];
    struct sfx_worker_arg wargs[SFX_MT_MAX_WORKERS];
    sfx_u32 spawned = 0u;

    if (use_mt) {
        /* Default 2 workers (+ main = 3 cores matching Sony Cpus_allowed=7)! */
        sfx_u32 want_w = ws->mt.max_workers ? ws->mt.max_workers : 2u;
        if (want_w > SFX_MT_MAX_WORKERS) want_w = SFX_MT_MAX_WORKERS;
        ctx->n_threads = 1u + want_w;
        for (sfx_u32 i = 0u; i < want_w; i++) {
            wargs[i].ctx = ctx; wargs[i].wid = i + 1u; tids[i] = 0ULL;
            if (ws->mt.spawn(&tids[i], &wargs[i], ws->mt.ctx) == 0) spawned++;
            else break;
        }
        __atomic_store_n(&ctx->n_threads, 1u + spawned, __ATOMIC_RELEASE);
    } else {
        ctx->n_threads = 1u;
    }

    sfx_mt_worker_loop(ctx, 0u);

    if (spawned > 0u) {
        sfx_mt_wake(ctx);
        for (sfx_u32 i = 0u; i < spawned; i++) ws->mt.join(tids[i], ws->mt.ctx);
    }

    sfx_err_t res = (sfx_err_t)__atomic_load_n(&ctx->err_code, __ATOMIC_ACQUIRE);
    if (ring_cap != 0ULL) ws->mt.free_fn(mem, ring_cap, ws->mt.ctx);
    return res;
}

/* Tiny 4:4:4 mismatched-subsampling Double Exposure fallback (e.g. 4:2:0 + 4:2:2) */
__attribute__((noinline)) static sfx_err_t sfx_dexp_mismatched_samp(
    struct sfx_workspace *ws, sfx_u32 n_strips, sfx_u32 pad_w, int is_max_luma)
{
    const struct sfx_jpeg_dec *d = &ws->dec1;
    sfx_u16 inv_wsum[560];
    for (sfx_u32 k = 0u; k < 48u; k++) inv_wsum[k] = 0u;
    for (sfx_u32 k = 48u; k < 560u; k++) inv_wsum[k] = (sfx_u16)((65536u + (k - 1u)) / k);

    sfx_u64 plane_sz = sfx_align64((sfx_u64)SFX_STRIP_H * (sfx_u64)pad_w);
    sfx_u8 *y2 = ws->st_pool, *cb2 = y2 + plane_sz, *cr2 = cb2 + plane_sz;
    sfx_u8 *y1 = cr2 + plane_sz, *cb1 = y1 + plane_sz, *cr1 = cb1 + plane_sz;

    for (sfx_u32 s = 0u; s < n_strips; s++) {
        sfx_err_t er = sfx_idct_strip_common(&ws->dec2, s, (const sfx_s16 (*)[64])0, (const sfx_u64 *)0,
                                             y2, pad_w, cb2, cr2, pad_w, 0);
        if (er != SFX_OK) return er;
        er = sfx_idct_strip_common(&ws->dec1, s, (const sfx_s16 (*)[64])0, (const sfx_u64 *)0,
                                   y1, pad_w, cb1, cr1, pad_w, 0);
        if (er != SFX_OK) return er;
        sfx_blend_planar_strip(y1, cb1, cr1, y2, cb2, cr2, pad_w, pad_w, d->ncomp, 0, is_max_luma, inv_wsum);
        er = sfx_fdct_strip_common(&ws->enc, d, s, y1, pad_w, cb1, cr1, pad_w, 0,
                                   (sfx_s16 (*)[64])0, (sfx_u64 *)0);
        if (er != SFX_OK) return er;
    }
    return SFX_OK;
}

static sfx_err_t sfx_run_pipeline_once(struct sfx_workspace *ws,
                                       const sfx_u8 *src, sfx_u32 src_len,
                                       const sfx_u8 *frame1_jpg, sfx_u32 frame1_len,
                                       sfx_u8 *dst, sfx_u32 dst_cap, sfx_u32 *out_len,
                                       sfx_mode_t mode, sfx_u32 shot_seed,
                                       sfx_u32 q_scale_pct,
                                       sfx_u16 *out_w, sfx_u16 *out_h) {
    sfx_err_t er = sfx_parse_jpeg(&ws->dec1, src, src_len, 0);
    if (er != SFX_OK) return er;

    const struct sfx_jpeg_dec *d = &ws->dec1;
    sfx_u32 height = d->height;
    sfx_u32 pad_w = d->mcus_x * (sfx_u32)d->mcu_w;
    sfx_u32 n_strips = (height + SFX_STRIP_H - 1u) / SFX_STRIP_H;
    sfx_u8  dsq = (ws->dsq_state >= 1u && ws->dsq_state <= 5u) ? ws->dsq_state : 0u;
    int true_desq = (dsq != 0u && mode != SFX_MODE_ANAMORPH_133 &&
                     mode != SFX_MODE_ANAMORPH_160 && mode != SFX_MODE_GALLERY_FRAME);
    sfx_u16 out_height = true_desq ? sfx_anam_desq_height(d->height, dsq) : d->height;
    if (out_height >= d->height) true_desq = 0;
    if (out_w) *out_w = d->width;
    if (out_h) *out_h = out_height;

    int is_dual_frame = (mode == SFX_MODE_DOUBLE_EXP || mode == SFX_MODE_LIVE_COMP);
    int dexp_same_samp = 0, anam_dual = 0;
    if (is_dual_frame) {
        if (!frame1_jpg || frame1_len == 0u) return SFX_ERR_BAD_ARG;
        er = sfx_parse_jpeg(&ws->dec2, frame1_jpg, frame1_len, 0);
        if (er != SFX_OK) return er;
        if (ws->dec2.width != d->width) return SFX_ERR_DEXP_MISMATCH;
        if (true_desq && ws->dec2.height == out_height) {
            anam_dual = 2;
        } else if (ws->dec2.height == d->height) {
            anam_dual = true_desq ? 1 : 0;
        } else {
            return SFX_ERR_DEXP_MISMATCH;
        }
        dexp_same_samp = (ws->dec2.ncomp == d->ncomp && ws->dec2.h_max == d->h_max && ws->dec2.v_max == d->v_max);
    }

    sfx_enc_init_header(&ws->enc, d, out_height, dst, dst_cap, q_scale_pct);
    if (ws->enc.overflow) return SFX_ERR_OUT_OVERFLOW;

    int has_grain = (mode == SFX_MODE_GRAIN_FINE || mode == SFX_MODE_GRAIN_CLASSIC ||
                     mode == SFX_MODE_GRAIN_800T || (ws->grain_level >= 1u && ws->grain_level <= 9u));
    if (has_grain) {
        sfx_build_grain_sheet(ws, mode, shot_seed);
    }

    sfx_u32 y_top = 0u, y_bot = out_height, h_act = out_height;
    if (!true_desq && (mode == SFX_MODE_ANAMORPH_133 || mode == SFX_MODE_ANAMORPH_160)) {
        sfx_u32 rnum = (mode == SFX_MODE_ANAMORPH_133) ? 300u : 100u;
        sfx_u32 rden = (mode == SFX_MODE_ANAMORPH_133) ? 400u : 160u;
        h_act = ((height * rnum + (rden >> 1)) / rden) & ~1u;
        if (h_act < 4u) h_act = 4u;
        if (h_act > height) h_act = height;
        y_top = ((height - h_act) >> 1) & ~1u;
        y_bot = y_top + h_act;
    }

    if (is_dual_frame && !true_desq && !dexp_same_samp) {
        er = sfx_dexp_mismatched_samp(ws, n_strips, pad_w, (mode == SFX_MODE_LIVE_COMP) ? 1 : 0);
    } else {
        int want_mt = (n_strips >= 16u && d->mcus_x * d->mcus_y >= 512u);
        sfx_u8 mist   = (ws->mist_mode < (sfx_u8)SFX_MIST_COUNT) ? ws->mist_mode : 0u;
        sfx_u8 chrome = (ws->color_chrome < (sfx_u8)SFX_CHROME_COUNT) ? ws->color_chrome : 0u;
        int want_halo = (mode == SFX_MODE_GRAIN_800T ||
                         (ws->grain_level >= 1u && ws->grain_level <= 9u && ws->grain_halation != 0u));
        sfx_u32 pk;
        if (true_desq || mode == SFX_MODE_ANAMORPH_133 || mode == SFX_MODE_ANAMORPH_160) {
            pk = SFX_PIPE_ANAM;
        } else if (is_dual_frame) {
            pk = SFX_PIPE_DEXP;
        } else if (mode == SFX_MODE_GALLERY_FRAME) {
            pk = SFX_PIPE_FRAME;
        } else if (want_halo || mist != 0u || chrome != 0u) {
            pk = SFX_PIPE_800T;
        } else {
            pk = SFX_PIPE_GRAIN;
        }
        er = sfx_run_unified_pipeline(ws, pk, mode, shot_seed, q_scale_pct, dst_cap, src_len,
                                      y_top, y_bot, h_act, out_height, anam_dual, want_mt);
    }
    if (er != SFX_OK) return er;

    sfx_enc_finish(&ws->enc);
    if (ws->enc.overflow) return SFX_ERR_OUT_OVERFLOW;
    *out_len = ws->enc.pos;
    return SFX_OK;
}

sfx_err_t sfx_process_jpeg(struct sfx_workspace *ws,
                           const sfx_u8 *src, sfx_u32 src_len,
                           const sfx_u8 *frame1_jpg, sfx_u32 frame1_len,
                           sfx_u8 *dst, sfx_u32 dst_cap, sfx_u32 *out_len,
                           sfx_mode_t mode, sfx_u32 shot_seed,
                           sfx_u16 *out_w, sfx_u16 *out_h) {
    if (!ws || !src || !dst || !out_len || src_len == 0u || dst_cap == 0u)
        return SFX_ERR_BAD_ARG;

    if (mode == SFX_MODE_OFF && (ws->grain_level == 0u || ws->grain_level > 9u) &&
        (ws->mist_mode == 0u || ws->mist_mode >= (sfx_u8)SFX_MIST_COUNT) &&
        (ws->color_chrome == 0u || ws->color_chrome >= (sfx_u8)SFX_CHROME_COUNT) &&
        (ws->dsq_state == 0u || ws->dsq_state > 5u)) {
        if (src_len > dst_cap) return SFX_ERR_OUT_OVERFLOW;
        sfx_memcpy(dst, src, src_len);
        *out_len = src_len;
        return SFX_OK;
    }

    static const sfx_u16 Q_SCALES_STD[3]   = { 100u, 165u, 260u };
    static const sfx_u16 Q_SCALES_TIGHT[3] = { 145u, 200u, 280u };
    int is_grain = (mode == SFX_MODE_GRAIN_FINE || mode == SFX_MODE_GRAIN_CLASSIC ||
                    mode == SFX_MODE_GRAIN_800T || (ws->grain_level >= 1u && ws->grain_level <= 9u));
    const sfx_u16 *q_scales = (is_grain && src_len >= 65536u &&
                               (sfx_u64)dst_cap * 100ULL < (sfx_u64)src_len * 135ULL)
                              ? Q_SCALES_TIGHT : Q_SCALES_STD;
    sfx_err_t er = SFX_ERR_OUT_OVERFLOW;
    for (sfx_u32 attempt = 0u; attempt < 3u; attempt++) {
        er = sfx_run_pipeline_once(ws, src, src_len, frame1_jpg, frame1_len,
                                   dst, dst_cap, out_len, mode, shot_seed,
                                   q_scales[attempt], out_w, out_h);
        if (er != SFX_ERR_OUT_OVERFLOW) return er;
    }
    return er;
}

/* =========================================================================
 * Wave 19 F-15: Exact Streaming Box-Filter 64x48 Y8 Ghost Extractor (768 B stack!)
 * Replaces point-sample overwrite (~9x aliasing) with true sum/cnt cell averaging!
 * ========================================================================= */

__attribute__((noinline)) static void sfx_ghost_flush_row(sfx_u32 rsum[SFX_GHOST_W], sfx_u16 rcnt[SFX_GHOST_W],
                                sfx_u8 *out_row) {
    for (sfx_u32 gx = 0u; gx < SFX_GHOST_W; gx++) {
        sfx_u32 cnt = rcnt[gx];
        out_row[gx] = (cnt > 0u) ? (sfx_u8)((rsum[gx] + (cnt >> 1)) / cnt) : 0u;
    }
}

sfx_err_t sfx_extract_ghost_64x48(struct sfx_jpeg_dec *dec,
                                  const sfx_u8 *src, sfx_u32 src_len,
                                  sfx_u8 out_y[SFX_GHOST_W * SFX_GHOST_H]) {
    if (!dec || !src || !out_y || src_len < 16u) return SFX_ERR_BAD_ARG;
    sfx_err_t er = sfx_parse_jpeg(dec, src, src_len, 0);
    if (er != SFX_OK) return er;
    if (dec->mcus_x == 0u || dec->mcus_y == 0u || dec->comp[0].h_samp == 0u || dec->comp[0].v_samp == 0u) {
        return SFX_ERR_UNSUP_SOF;
    }

    sfx_u32 y_bw = dec->mcus_x * (sfx_u32)dec->comp[0].h_samp;
    sfx_u32 y_bh = dec->mcus_y * (sfx_u32)dec->comp[0].v_samp;
    sfx_u32 qt0  = (sfx_u32)dec->qt[dec->comp[0].qt_id][0];
    sfx_memzero(out_y, SFX_GHOST_W * SFX_GHOST_H);

    /* 768 B stack sliding 2-row box-filter accumulator (handles both 4:2:2 & 4:2:0!) */
    sfx_u32 rsum[2][SFX_GHOST_W];
    sfx_u16 rcnt[2][SFX_GHOST_W];
    sfx_memzero(rsum, (sfx_u32)sizeof(rsum));
    sfx_memzero(rcnt, (sfx_u32)sizeof(rcnt));

    const int down_y = (y_bh >= SFX_GHOST_H);
    sfx_u32 cur_gy = 0u;
    sfx_s16 blk[64];
    sfx_u64 nz = 0ULL;

    for (sfx_u32 my = 0u; my < dec->mcus_y; my++) {
        if (!down_y) {
            sfx_memzero(rsum, (sfx_u32)sizeof(rsum));
            sfx_memzero(rcnt, (sfx_u32)sizeof(rcnt));
        }
        for (sfx_u32 mx = 0u; mx < dec->mcus_x; mx++) {
            if (dec->restart_interval != 0u && dec->mcu_since_rst == dec->restart_interval) {
                sfx_consume_restart(dec);
            }
            for (sfx_u32 c = 0u; c < dec->ncomp; c++) {
                sfx_u32 hs = dec->comp[c].h_samp, vs = dec->comp[c].v_samp;
                for (sfx_u32 bv = 0u; bv < vs; bv++) {
                    for (sfx_u32 bh = 0u; bh < hs; bh++) {
                        if (!sfx_decode_block_zz(dec, c, blk, &nz)) return SFX_ERR_DECODE_SCAN;
                        if (c == 0u) {
                            sfx_u32 lum = (sfx_u32)sfx_clamp_u8(128 + (((sfx_s32)blk[0] * (sfx_s32)qt0 + 4) >> 3));
                            sfx_u32 bx = mx * hs + bh;
                            sfx_u32 gx0 = (bx * SFX_GHOST_W) / y_bw;
                            sfx_u32 gx1 = ((bx + 1u) * SFX_GHOST_W) / y_bw;
                            if (gx1 <= gx0) gx1 = gx0 + 1u;

                            sfx_u32 slot = bv & 1u;
                            if (down_y) {
                                sfx_u32 gy = ((my * vs + bv) * SFX_GHOST_H) / y_bh;
                                if (gy >= SFX_GHOST_H) gy = SFX_GHOST_H - 1u;
                                while (gy >= cur_gy + 2u && cur_gy < SFX_GHOST_H) {
                                    sfx_ghost_flush_row(rsum[cur_gy & 1u], rcnt[cur_gy & 1u],
                                                        out_y + cur_gy * SFX_GHOST_W);
                                    sfx_memzero(rsum[cur_gy & 1u], SFX_GHOST_W * 4u);
                                    sfx_memzero(rcnt[cur_gy & 1u], SFX_GHOST_W * 2u);
                                    cur_gy++;
                                }
                                slot = gy & 1u;
                            }
                            for (sfx_u32 gx = gx0; gx < gx1 && gx < SFX_GHOST_W; gx++) {
                                rsum[slot][gx] += lum;
                                rcnt[slot][gx]++;
                            }
                        }
                    }
                }
            }
            dec->mcu_since_rst++;
        }
        if (!down_y) {
            sfx_u32 vs = dec->comp[0].v_samp;
            for (sfx_u32 bv = 0u; bv < vs; bv++) {
                sfx_u32 by = my * vs + bv;
                sfx_u32 gy0 = (by * SFX_GHOST_H) / y_bh;
                sfx_u32 gy1 = ((by + 1u) * SFX_GHOST_H) / y_bh;
                if (gy1 <= gy0) gy1 = gy0 + 1u;
                sfx_u8 row_tmp[SFX_GHOST_W];
                sfx_ghost_flush_row(rsum[bv & 1u], rcnt[bv & 1u], row_tmp);
                for (sfx_u32 gy = gy0; gy < gy1 && gy < SFX_GHOST_H; gy++) {
                    sfx_memcpy(out_y + gy * SFX_GHOST_W, row_tmp, SFX_GHOST_W);
                }
            }
        }
    }

    if (down_y) {
        for (sfx_u32 i = 0u; i < 2u && cur_gy < SFX_GHOST_H; i++, cur_gy++) {
            sfx_ghost_flush_row(rsum[cur_gy & 1u], rcnt[cur_gy & 1u], out_y + cur_gy * SFX_GHOST_W);
        }
    }
    return SFX_OK;
}
