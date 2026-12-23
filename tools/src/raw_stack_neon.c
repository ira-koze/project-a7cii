/*
 * raw_stack_neon.c — Pure-Integer ARM64 NEON 14-Bit RAW Stacker, Even-Pixel Bayer 2D Registration,
 *                    Sony Uncompressed 14-Bit ARW TIFF/SubIFD Parser, Adobe DNG 1.4 (27-tag) &
 *                    CinemaDNG 1.4 (31-tag + SMPTE ST 12-1 BCD TimeCodes) Emitters,
 *                    and Menu-Safe Capture Guard (`raw_stack_c2_v1` v2).
 *
 * Invariants:
 *   - 0 floating-point types or instructions (100% pure integer + ARM64 NEON integer SIMD)
 *   - 0 libc calls / 0 malloc / 0 heap (caller passes bounded anonymous mmap scratch!)
 *   - Bit-exact parity between ARM64 NEON and RS_FORCE_SCALAR reference across all kernels
 *   - Zero overflow: 16 frames * 16,383 = 262,128 << 2^32 (u32 accumulator via uaddw/uaddw2!)
 *   - Exact RGGB CFA phase preservation on static stacks, handheld stacks, and CinemaDNG frames!
 */
#include "raw_stack_core.h"

#if defined(__aarch64__) && !defined(RS_FORCE_SCALAR)
#include <arm_neon.h>
#define RS_USE_NEON 1
#else
#define RS_USE_NEON 0
#endif

static inline __attribute__((unused)) void rs_zero(void *dst, u32 n) {
    u8 *p = (u8 *)dst;
    while (n--) *p++ = 0u;
}

static inline __attribute__((unused)) void rs_copy(void *dst, const void *src, u32 n) {
    u8 *d = (u8 *)dst;
    const u8 *s = (const u8 *)src;
    while (n--) *d++ = *s++;
}

static inline u16 rs_rd_u16_le(const u8 *p) {
    return (u16)((u16)p[0] | ((u16)p[1] << 8));
}

static inline u32 rs_rd_u32_le(const u8 *p) {
    return (u32)p[0] | ((u32)p[1] << 8) | ((u32)p[2] << 16) | ((u32)p[3] << 24);
}

static inline void rs_wr_u16_le(u8 *p, u16 v) {
    p[0] = (u8)(v & 0xFFu);
    p[1] = (u8)((v >> 8) & 0xFFu);
}

static inline void rs_wr_u32_le(u8 *p, u32 v) {
    p[0] = (u8)(v & 0xFFu);
    p[1] = (u8)((v >> 8) & 0xFFu);
    p[2] = (u8)((v >> 16) & 0xFFu);
    p[3] = (u8)((v >> 24) & 0xFFu);
}

static inline void rs_wr_i32_le(u8 *p, i32 v) {
    rs_wr_u32_le(p, (u32)v);
}

/* =========================================================================
 * 1. ARM64 NEON Pure-Integer 14-Bit Bayer Accumulation, Clamp-Copy & Finalize
 * ========================================================================= */

/* Widen-accumulate 14-bit u16 pixels into u32 sum buffer: acc[i] += src[i].
 * Uses hardware ARM64 NEON UADDW + UADDW2 (8 pixels per iteration). */
void rs_neon_accum_u16_to_u32(u32 *acc, const u16 *src, u32 n) {
    u32 i = 0u;
#if RS_USE_NEON
    for (; i + 8u <= n; i += 8u) {
        uint16x8_t s  = vld1q_u16(src + i);
        uint32x4_t a0 = vld1q_u32(acc + i);
        uint32x4_t a1 = vld1q_u32(acc + i + 4u);
        a0 = vaddw_u16(a0, vget_low_u16(s));
        a1 = vaddw_high_u16(a1, s);
        vst1q_u32(acc + i, a0);
        vst1q_u32(acc + i + 4u, a1);
    }
#endif
    for (; i < n; i++) {
        acc[i] += (u32)src[i];
    }
}

/* Accumulate one Bayer row shifted horizontally by EVEN dx (preserves exact RGGB phase!). */
void rs_neon_accum_row_shifted(u32 *acc, const u16 *src_row, u32 width, i32 dx) {
    if (width < 2u) return;
    dx &= ~1;
    if (dx == 0) {
        rs_neon_accum_u16_to_u32(acc, src_row, width);
        return;
    }
    i32 w = (i32)width;
    i32 x_start = (dx < 0) ? (-dx) : 0;
    i32 x_end   = (dx > 0) ? (w - dx) : w;
    if (x_start > w) x_start = w;
    if (x_end < x_start) x_end = x_start;

    for (i32 x = 0; x < x_start; x++) {
        u32 sx = (u32)(x & 1);
        acc[x] += (u32)src_row[sx];
    }
    if (x_end > x_start) {
        rs_neon_accum_u16_to_u32(acc + (u32)x_start, src_row + (u32)(x_start + dx), (u32)(x_end - x_start));
    }
    for (i32 x = x_end; x < w; x++) {
        u32 sx = (width - 2u) + (u32)(x & 1);
        acc[x] += (u32)src_row[sx];
    }
}

/* Power-of-2 rounded average: dst[i] = min(16383, (acc[i] + (1 << (shift - 1))) >> shift). */
void rs_neon_finalize_pow2_u32_to_u16(u16 *dst, const u32 *acc, u32 n, u32 shift) {
    u32 i = 0u;
    u32 half = (shift > 0u) ? (1u << (shift - 1u)) : 0u;
#if RS_USE_NEON
    uint16x8_t vmax14 = vdupq_n_u16(RS_RAW14_MAX);
    if (shift == 2u) {
        for (; i + 8u <= n; i += 8u) {
            uint32x4_t a0 = vld1q_u32(acc + i);
            uint32x4_t a1 = vld1q_u32(acc + i + 4u);
            uint16x4_t lo = vrshrn_n_u32(a0, 2);
            uint16x8_t r  = vrshrn_high_n_u32(lo, a1, 2);
            r = vminq_u16(r, vmax14);
            vst1q_u16(dst + i, r);
        }
    } else if (shift == 3u) {
        for (; i + 8u <= n; i += 8u) {
            uint32x4_t a0 = vld1q_u32(acc + i);
            uint32x4_t a1 = vld1q_u32(acc + i + 4u);
            uint16x4_t lo = vrshrn_n_u32(a0, 3);
            uint16x8_t r  = vrshrn_high_n_u32(lo, a1, 3);
            r = vminq_u16(r, vmax14);
            vst1q_u16(dst + i, r);
        }
    } else if (shift == 4u) {
        for (; i + 8u <= n; i += 8u) {
            uint32x4_t a0 = vld1q_u32(acc + i);
            uint32x4_t a1 = vld1q_u32(acc + i + 4u);
            uint16x4_t lo = vrshrn_n_u32(a0, 4);
            uint16x8_t r  = vrshrn_high_n_u32(lo, a1, 4);
            r = vminq_u16(r, vmax14);
            vst1q_u16(dst + i, r);
        }
    }
#endif
    for (; i < n; i++) {
        u32 v = (acc[i] + half) >> shift;
        dst[i] = (v > RS_RAW14_MAX) ? (u16)RS_RAW14_MAX : (u16)v;
    }
}

/* Arbitrary N-frame rounded integer average: min(16383, (sum + N/2) / N) */
void rs_neon_finalize_div_u32_to_u16(u16 *dst, const u32 *acc, u32 n, u32 divisor) {
    if (divisor == 0u) return;
    if (divisor == 4u)  { rs_neon_finalize_pow2_u32_to_u16(dst, acc, n, 2u); return; }
    if (divisor == 8u)  { rs_neon_finalize_pow2_u32_to_u16(dst, acc, n, 3u); return; }
    if (divisor == 16u) { rs_neon_finalize_pow2_u32_to_u16(dst, acc, n, 4u); return; }
    u32 half = divisor >> 1;
    for (u32 i = 0u; i < n; i++) {
        u32 v = (acc[i] + half) / divisor;
        dst[i] = (v > RS_RAW14_MAX) ? (u16)RS_RAW14_MAX : (u16)v;
    }
}

/* Lossless 14-bit linear clamp-copy for CinemaDNG streaming (bit-exact on 0..16383!) */
void rs_neon_clamp14_copy_u16(u16 *dst, const u16 *src, u32 n) {
    u32 i = 0u;
#if RS_USE_NEON
    uint16x8_t vmax14 = vdupq_n_u16(RS_RAW14_MAX);
    for (; i + 8u <= n; i += 8u) {
        uint16x8_t v = vld1q_u16(src + i);
        vst1q_u16(dst + i, vminq_u16(v, vmax14));
    }
#endif
    for (; i < n; i++) {
        u16 v = src[i];
        dst[i] = (v > RS_RAW14_MAX) ? (u16)RS_RAW14_MAX : v;
    }
}

/* Fast ARM64 NEON 14-bit Bayer statistics (sum / min / max) */
void rs_neon_bayer_stats_u16(const u16 *src, u32 n, u64 *sum_out, u16 *min_out, u16 *max_out) {
    u64 sum = 0ULL;
    u16 mn = 0xFFFFu, mx = 0u;
    u32 i = 0u;
#if RS_USE_NEON
    if (n >= 8u) {
        uint64x2_t vsum64 = vdupq_n_u64(0ULL);
        uint16x8_t vmin   = vdupq_n_u16(0xFFFFu);
        uint16x8_t vmax   = vdupq_n_u16(0u);
        for (; i + 8u <= n; i += 8u) {
            uint16x8_t v = vld1q_u16(src + i);
            vmin = vminq_u16(vmin, v);
            vmax = vmaxq_u16(vmax, v);
            uint32x4_t p32 = vpaddlq_u16(v);
            vsum64 = vpadalq_u32(vsum64, p32);
        }
        sum = vgetq_lane_u64(vsum64, 0) + vgetq_lane_u64(vsum64, 1);
        mn  = vminvq_u16(vmin);
        mx  = vmaxvq_u16(vmax);
    }
#endif
    for (; i < n; i++) {
        u16 v = src[i];
        sum += (u64)v;
        if (v < mn) mn = v;
        if (v > mx) mx = v;
    }
    if (sum_out) *sum_out = sum;
    if (min_out) *min_out = mn;
    if (max_out) *max_out = mx;
}

/* =========================================================================
 * 2. Handheld 2D Block-Matching Registration (Exact 2x2 Bayer Even Steps!)
 * ========================================================================= */

u32 rs_extract_superpixel_patch(const u16 *bayer_band, u32 width, u32 band_h,
                                u32 x0_even, u32 y0_even, u32 patch_sw, u32 patch_sh,
                                u16 *out_patch) {
    if (!bayer_band || !out_patch || patch_sw == 0u || patch_sh == 0u) return RS_ERR_BAD_ARG;
    x0_even &= ~1u;
    y0_even &= ~1u;
    if (x0_even + patch_sw * 2u > width || y0_even + patch_sh * 2u > band_h) {
        return RS_ERR_BAD_ARG;
    }
    for (u32 v = 0u; v < patch_sh; v++) {
        const u16 *r0 = bayer_band + (y0_even + v * 2u) * width + x0_even;
        const u16 *r1 = r0 + width;
        u16 *dst = out_patch + v * patch_sw;
        for (u32 u = 0u; u < patch_sw; u++) {
            u32 s = (u32)r0[u * 2u] + (u32)r0[u * 2u + 1u]
                  + (u32)r1[u * 2u] + (u32)r1[u * 2u + 1u] + 2u;
            dst[u] = (u16)(s >> 2);
        }
    }
    return RS_OK;
}

u64 rs_neon_patch_sad_u16(const u16 *ref, u32 ref_stride,
                          const u16 *cur, u32 cur_stride,
                          u32 cw, u32 ch) {
    u64 total = 0ULL;
    for (u32 y = 0u; y < ch; y++) {
        const u16 *a = ref + y * ref_stride;
        const u16 *b = cur + y * cur_stride;
        u32 x = 0u;
#if RS_USE_NEON
        if (cw >= 8u) {
            uint32x4_t vsum = vdupq_n_u32(0u);
            for (; x + 8u <= cw; x += 8u) {
                uint16x8_t va = vld1q_u16(a + x);
                uint16x8_t vb = vld1q_u16(b + x);
                uint16x8_t diff = vabdq_u16(va, vb);
                vsum = vpadalq_u16(vsum, diff);
            }
            total += (u64)vaddvq_u32(vsum);
        }
#endif
        for (; x < cw; x++) {
            u16 va = a[x], vb = b[x];
            total += (u64)((va >= vb) ? (va - vb) : (vb - va));
        }
    }
    return total;
}

struct rs_shift rs_estimate_bayer_shift(const u16 *ref_patch, const u16 *cur_patch,
                                        u32 pw, u32 ph, i32 max_super_shift) {
    struct rs_shift best = { 0, 0, 0xFFFFFFFFFFFFFFFFULL };
    if (!ref_patch || !cur_patch || pw < 8u || ph < 8u) return best;
    if (max_super_shift < 0) max_super_shift = 0;
    if (max_super_shift > RS_ALIGN_MAX_SUPER) max_super_shift = RS_ALIGN_MAX_SUPER;
    while (max_super_shift > 0 &&
           ((u32)(2 * max_super_shift) + 4u >= pw || (u32)(2 * max_super_shift) + 4u >= ph)) {
        max_super_shift--;
    }

    u32 margin = (u32)max_super_shift;
    u32 cw = pw - 2u * margin;
    u32 ch = ph - 2u * margin;
    const u16 *ref_core = ref_patch + margin * pw + margin;

    i32 best_sx = 0, best_sy = 0;
    u32 best_l1 = 0xFFFFFFFFu;
    for (i32 sy = -max_super_shift; sy <= max_super_shift; sy++) {
        u32 cy = (u32)((i32)margin + sy);
        for (i32 sx = -max_super_shift; sx <= max_super_shift; sx++) {
            u32 cx = (u32)((i32)margin + sx);
            const u16 *cur_core = cur_patch + cy * pw + cx;
            u64 sad = rs_neon_patch_sad_u16(ref_core, pw, cur_core, pw, cw, ch);
            u32 l1 = (u32)((sx < 0 ? -sx : sx) + (sy < 0 ? -sy : sy));
            if (sad < best.min_sad || (sad == best.min_sad && l1 < best_l1)) {
                best.min_sad = sad;
                best_sx = sx;
                best_sy = sy;
                best_l1 = l1;
            }
        }
    }
    best.dx = best_sx * 2;
    best.dy = best_sy * 2;
    return best;
}

/* =========================================================================
 * 3. Sony Uncompressed 14-Bit ARW TIFF/SubIFD Parser (Read-Only)
 * ========================================================================= */

static u32 rs_tiff_read_val_u32(const u8 *buf, u32 len, u16 type, u32 count, u32 val_or_off) {
    if (count == 0u) return 0u;
    if (type == 3u) { /* SHORT */
        if (count <= 2u) return val_or_off & 0xFFFFu;
        if ((u64)val_or_off + 2ULL <= (u64)len) return (u32)rs_rd_u16_le(buf + val_or_off);
    } else if (type == 4u) { /* LONG */
        if (count == 1u) return val_or_off;
        if ((u64)val_or_off + 4ULL <= (u64)len) return rs_rd_u32_le(buf + val_or_off);
    } else if (type == 1u) { /* BYTE */
        if (count <= 4u) return val_or_off & 0xFFu;
        if ((u64)val_or_off + 1ULL <= (u64)len) return (u32)buf[val_or_off];
    }
    return 0u;
}

struct rs_ifd_parsed {
    u32 width, height, bps, comp, photo, spp, rows_per_strip;
    u32 strip_count, strip_off_val, strip_off_type;
    u32 strip_cnt_val, strip_cnt_type;
    u32 black_level, white_level;
    u8  has_black, has_white, has_cfa, has_neutral;
    u8  cfa[4];
    u32 neutral[6];
    u32 subifd_cnt;
    u32 subifds[4];
    u32 next_ifd;
};

static int rs_parse_one_ifd(const u8 *buf, u32 len, u32 ifd_off, struct rs_ifd_parsed *out) {
    rs_zero(out, (u32)sizeof(*out));
    if ((u64)ifd_off + 2ULL > (u64)len) return 0;
    u16 nent = rs_rd_u16_le(buf + ifd_off);
    if (nent == 0u || nent > 256u) return 0;
    u64 end_off = (u64)ifd_off + 2ULL + (u64)nent * 12ULL + 4ULL;
    if (end_off > (u64)len) return 0;

    out->spp = 1u;
    for (u32 i = 0u; i < nent; i++) {
        const u8 *e = buf + ifd_off + 2u + i * 12u;
        u16 tag   = rs_rd_u16_le(e + 0u);
        u16 type  = rs_rd_u16_le(e + 2u);
        u32 count = rs_rd_u32_le(e + 4u);
        u32 voff  = rs_rd_u32_le(e + 8u);

        if (tag == 256u) out->width = rs_tiff_read_val_u32(buf, len, type, count, voff);
        else if (tag == 257u) out->height = rs_tiff_read_val_u32(buf, len, type, count, voff);
        else if (tag == 258u) out->bps = rs_tiff_read_val_u32(buf, len, type, count, voff);
        else if (tag == 259u) out->comp = rs_tiff_read_val_u32(buf, len, type, count, voff);
        else if (tag == 262u) out->photo = rs_tiff_read_val_u32(buf, len, type, count, voff);
        else if (tag == 273u) {
            out->strip_count = count;
            out->strip_off_val = voff;
            out->strip_off_type = type;
        } else if (tag == 277u) out->spp = rs_tiff_read_val_u32(buf, len, type, count, voff);
        else if (tag == 278u) out->rows_per_strip = rs_tiff_read_val_u32(buf, len, type, count, voff);
        else if (tag == 279u) {
            out->strip_cnt_val = voff;
            out->strip_cnt_type = type;
        } else if (tag == 330u && (type == 4u || type == 13u)) { /* SubIFDs */
            u32 nsub = (count > 4u) ? 4u : count;
            if (count == 1u) {
                out->subifds[0] = voff;
                out->subifd_cnt = 1u;
            } else if ((u64)voff + (u64)nsub * 4ULL <= (u64)len) {
                for (u32 k = 0u; k < nsub; k++) out->subifds[k] = rs_rd_u32_le(buf + voff + k * 4u);
                out->subifd_cnt = nsub;
            }
        } else if (tag == 33422u && type == 1u && count == 4u) {
            out->cfa[0] = e[8]; out->cfa[1] = e[9]; out->cfa[2] = e[10]; out->cfa[3] = e[11];
            out->has_cfa = 1u;
        } else if (tag == 50714u) {
            if (type == 5u && (u64)voff + 8ULL <= (u64)len) {
                u32 num = rs_rd_u32_le(buf + voff), den = rs_rd_u32_le(buf + voff + 4u);
                if (den > 0u) { out->black_level = num / den; out->has_black = 1u; }
            } else {
                out->black_level = rs_tiff_read_val_u32(buf, len, type, count, voff);
                out->has_black = 1u;
            }
        } else if (tag == 50717u) {
            out->white_level = rs_tiff_read_val_u32(buf, len, type, count, voff);
            out->has_white = 1u;
        } else if (tag == 50728u && type == 5u && count == 3u) {
            if ((u64)voff + 24ULL <= (u64)len) {
                for (u32 k = 0u; k < 6u; k++) out->neutral[k] = rs_rd_u32_le(buf + voff + k * 4u);
                out->has_neutral = 1u;
            }
        }
    }
    out->next_ifd = rs_rd_u32_le(buf + ifd_off + 2u + (u32)nent * 12u);
    return 1;
}

static u32 rs_validate_cfa_ifd(const u8 *hdr_buf, u32 hdr_len, u64 file_size,
                               const struct rs_ifd_parsed *cfa, const struct rs_ifd_parsed *root,
                               struct rs_arw_info *out) {
    if (cfa->photo != 32803u) return RS_ERR_NO_CFA_IFD;
    if (cfa->comp != 1u) return RS_ERR_UNSUP_COMP;
    if ((cfa->bps != 14u && cfa->bps != 16u) || cfa->spp != 1u) return RS_ERR_UNSUP_BPS;
    if (cfa->width < RS_MIN_WIDTH || cfa->width > RS_MAX_WIDTH ||
        cfa->height < RS_MIN_HEIGHT || cfa->height > RS_MAX_HEIGHT ||
        (cfa->width & 1u) != 0u || (cfa->height & 1u) != 0u) {
        return RS_ERR_BAD_DIMS;
    }
    if (cfa->strip_count == 0u) return RS_ERR_TRUNCATED;

    u64 need_bytes = (u64)cfa->width * (u64)cfa->height * 2ULL;
    u32 first_off = 0u;
    u64 total_strip_bytes = 0ULL;

    if (cfa->strip_count == 1u) {
        first_off = cfa->strip_off_val;
        total_strip_bytes = (u64)cfa->strip_cnt_val;
        if (total_strip_bytes == 0ULL) total_strip_bytes = need_bytes;
    } else {
        u32 esz_o = (cfa->strip_off_type == 3u) ? 2u : 4u;
        u32 esz_c = (cfa->strip_cnt_type == 3u) ? 2u : 4u;
        if ((u64)cfa->strip_off_val + (u64)cfa->strip_count * esz_o > (u64)hdr_len ||
            (u64)cfa->strip_cnt_val + (u64)cfa->strip_count * esz_c > (u64)hdr_len) {
            return RS_ERR_TRUNCATED;
        }
        u64 prev_end = 0ULL;
        for (u32 s = 0u; s < cfa->strip_count; s++) {
            u32 so = (esz_o == 2u) ? (u32)rs_rd_u16_le(hdr_buf + cfa->strip_off_val + s * 2u)
                                   : rs_rd_u32_le(hdr_buf + cfa->strip_off_val + s * 4u);
            u32 sc = (esz_c == 2u) ? (u32)rs_rd_u16_le(hdr_buf + cfa->strip_cnt_val + s * 2u)
                                   : rs_rd_u32_le(hdr_buf + cfa->strip_cnt_val + s * 4u);
            if (s == 0u) first_off = so;
            else if ((u64)so != prev_end) return RS_ERR_UNSUP_COMP;
            prev_end = (u64)so + (u64)sc;
            total_strip_bytes += (u64)sc;
        }
    }

    if (total_strip_bytes < need_bytes || (u64)first_off + need_bytes > file_size) {
        return RS_ERR_TRUNCATED;
    }

    rs_zero(out, (u32)sizeof(*out));
    out->width             = cfa->width;
    out->height            = cfa->height;
    out->bits_per_sample   = cfa->bps;
    out->compression       = cfa->comp;
    out->photometric       = cfa->photo;
    out->samples_per_pixel = cfa->spp;
    out->rows_per_strip    = cfa->rows_per_strip ? cfa->rows_per_strip : cfa->height;
    out->strip_count       = cfa->strip_count;
    out->strip_offset      = first_off;
    out->strip_bytes       = (u32)need_bytes;
    out->black_level       = cfa->has_black ? cfa->black_level :
                             (root && root->has_black ? root->black_level : RS_DEFAULT_BLACK_LEVEL);
    out->white_level       = cfa->has_white ? cfa->white_level :
                             (root && root->has_white ? root->white_level : RS_DEFAULT_WHITE_LEVEL);
    if (cfa->has_cfa) {
        for (u32 k = 0u; k < 4u; k++) out->cfa_pattern[k] = cfa->cfa[k];
    } else {
        out->cfa_pattern[0] = 0u; out->cfa_pattern[1] = 1u;
        out->cfa_pattern[2] = 1u; out->cfa_pattern[3] = 2u; /* IMX710 RGGB */
    }
    if (cfa->has_neutral) {
        for (u32 k = 0u; k < 6u; k++) out->as_shot_neutral[k] = cfa->neutral[k];
        out->has_neutral = 1u;
    } else if (root && root->has_neutral) {
        for (u32 k = 0u; k < 6u; k++) out->as_shot_neutral[k] = root->neutral[k];
        out->has_neutral = 1u;
    }
    out->is_multi_strip = (cfa->strip_count > 1u) ? 1u : 0u;
    return RS_OK;
}

u32 rs_arw_parse_header(const u8 *hdr_buf, u32 hdr_len, u64 file_size, struct rs_arw_info *out) {
    if (!hdr_buf || !out || hdr_len < 16u || file_size < 16ULL) return RS_ERR_BAD_ARG;
    if (hdr_buf[0] != 'I' || hdr_buf[1] != 'I' || rs_rd_u16_le(hdr_buf + 2u) != 42u) {
        return RS_ERR_BAD_TIFF;
    }
    u32 ifd0_off = rs_rd_u32_le(hdr_buf + 4u);
    struct rs_ifd_parsed ifd0;
    if (!rs_parse_one_ifd(hdr_buf, hdr_len, ifd0_off, &ifd0)) return RS_ERR_BAD_TIFF;

    if (ifd0.photo == 32803u) {
        return rs_validate_cfa_ifd(hdr_buf, hdr_len, file_size, &ifd0, &ifd0, out);
    }

    u32 last_cfa_err = RS_ERR_NO_CFA_IFD;
    for (u32 s = 0u; s < ifd0.subifd_cnt; s++) {
        struct rs_ifd_parsed sub;
        if (rs_parse_one_ifd(hdr_buf, hdr_len, ifd0.subifds[s], &sub) && sub.photo == 32803u) {
            u32 rc = rs_validate_cfa_ifd(hdr_buf, hdr_len, file_size, &sub, &ifd0, out);
            if (rc == RS_OK) return RS_OK;
            last_cfa_err = rc;
        }
    }

    u32 cur_off = ifd0.next_ifd;
    for (u32 step = 0u; step < 4u && cur_off != 0u; step++) {
        struct rs_ifd_parsed nxt;
        if (!rs_parse_one_ifd(hdr_buf, hdr_len, cur_off, &nxt)) break;
        if (nxt.photo == 32803u) {
            u32 rc = rs_validate_cfa_ifd(hdr_buf, hdr_len, file_size, &nxt, &ifd0, out);
            if (rc == RS_OK) return RS_OK;
            last_cfa_err = rc;
        }
        cur_off = nxt.next_ifd;
    }
    return last_cfa_err;
}

/* =========================================================================
 * 4. SMPTE ST 12-1 BCD Timecode Engine, Adobe DNG 1.4 (27-tag) & CinemaDNG 1.4 (31-tag)
 * ========================================================================= */

static inline u8 rs_to_bcd(u32 v) {
    u32 tens = (v / 10u) % 10u;
    u32 ones = v % 10u;
    return (u8)((tens << 4) | ones);
}

/* Encode integer frame counter into 8-byte SMPTE ST 12-1 (SMPTE 12M) BCD TimeCodes tag (0xC763):
 *   bcd[0] = frames BCD | (drop_frame ? 0x40 : 0)
 *   bcd[1] = seconds BCD
 *   bcd[2] = minutes BCD
 *   bcd[3] = hours BCD (0..23)
 *   bcd[4..7] = 0 (Binary Groups / User Bits)
 */
void rs_smpte_frames_to_bcd(u32 total_frames, u32 timebase, u32 drop_frame, u8 out_bcd[8]) {
    if (!out_bcd) return;
    if (timebase < 1u || timebase > 60u) timebase = RS_CDNG_TB_24;
    u32 f_per_day = timebase * 3600u * 24u;
    u32 rem = total_frames % f_per_day;
    u32 ff = rem % timebase;
    u32 secs = rem / timebase;
    u32 ss = secs % 60u;
    u32 mins = secs / 60u;
    u32 mm = mins % 60u;
    u32 hh = (mins / 60u) % 24u;

    out_bcd[0] = (u8)(rs_to_bcd(ff) | (drop_frame ? 0x40u : 0u));
    out_bcd[1] = rs_to_bcd(ss);
    out_bcd[2] = rs_to_bcd(mm);
    out_bcd[3] = rs_to_bcd(hh);
    out_bcd[4] = 0u;
    out_bcd[5] = 0u;
    out_bcd[6] = 0u;
    out_bcd[7] = 0u;
}

void rs_smpte_bcd_to_str(const u8 bcd[8], char out_str[12]) {
    if (!bcd || !out_str) return;
    u8 ff = bcd[0] & 0x3Fu;
    u8 ss = bcd[1] & 0x7Fu;
    u8 mm = bcd[2] & 0x7Fu;
    u8 hh = bcd[3] & 0x3Fu;
    char sep = (bcd[0] & 0x40u) ? ';' : ':';
    out_str[0]  = (char)('0' + ((hh >> 4) & 0xFu));
    out_str[1]  = (char)('0' + (hh & 0xFu));
    out_str[2]  = ':';
    out_str[3]  = (char)('0' + ((mm >> 4) & 0xFu));
    out_str[4]  = (char)('0' + (mm & 0xFu));
    out_str[5]  = ':';
    out_str[6]  = (char)('0' + ((ss >> 4) & 0xFu));
    out_str[7]  = (char)('0' + (ss & 0xFu));
    out_str[8]  = sep;
    out_str[9]  = (char)('0' + ((ff >> 4) & 0xFu));
    out_str[10] = (char)('0' + (ff & 0xFu));
    out_str[11] = '\0';
}

static void rs_put_ifd_entry(u8 *dst, u16 tag, u16 type, u32 count, u32 val_or_off) {
    rs_wr_u16_le(dst + 0u, tag);
    rs_wr_u16_le(dst + 2u, type);
    rs_wr_u32_le(dst + 4u, count);
    rs_wr_u32_le(dst + 8u, val_or_off);
}

/* Sony ILCE-7CM2 (IMX710) calibrated XYZ -> Camera ColorMatrix1 (StdA) & ColorMatrix2 (D65) x10000 */
static const i32 RS_CM1_STDA[9] = {
     8049, -2381,  -764,
    -4612, 12556,  2295,
     -759,  1791,  6190
};
static const i32 RS_CM2_D65[9] = {
     7281, -2108,  -733,
    -4451, 12369,  2324,
     -716,  1682,  6214
};

static u32 rs_dng_build_header_impl(const struct rs_dng_params *p, u32 is_cdng,
                                    u8 *out_buf, u32 out_cap,
                                    u32 *hdr_len_out, u32 *pixel_off_out) {
    if (!p || !out_buf || out_cap < RS_DNG_HDR_MAX_BYTES) return RS_ERR_BAD_ARG;
    if (p->width < RS_MIN_WIDTH || p->width > RS_MAX_WIDTH ||
        p->height < RS_MIN_HEIGHT || p->height > RS_MAX_HEIGHT ||
        (p->width & 1u) != 0u || (p->height & 1u) != 0u) {
        return RS_ERR_BAD_DIMS;
    }
    rs_zero(out_buf, RS_DNG_HDR_MAX_BYTES);

    static const char s_make[]         = "Sony";
    static const char s_model[]        = "ILCE-7CM2";
    static const char s_ucm[]          = "Sony ILCE-7CM2";
    static const char s_default_reel[] = "A001_C0001";

    u32 n_tags = is_cdng ? RS_CDNG_TAG_COUNT : RS_DNG_TAG_COUNT;

    out_buf[0] = 'I'; out_buf[1] = 'I';
    rs_wr_u16_le(out_buf + 2u, 42u);
    rs_wr_u32_le(out_buf + 4u, 8u);
    rs_wr_u16_le(out_buf + 8u, (u16)n_tags);

    u32 val_pos = 10u + n_tags * 12u + 4u;
    val_pos = (val_pos + 3u) & ~3u;

    /* Standard out-of-line payloads */
    u32 off_make = val_pos;
    rs_copy(out_buf + val_pos, s_make, 5u);
    val_pos = (val_pos + 5u + 3u) & ~3u;

    u32 off_model = val_pos;
    rs_copy(out_buf + val_pos, s_model, 10u);
    val_pos = (val_pos + 10u + 3u) & ~3u;

    u32 off_ucm = val_pos;
    rs_copy(out_buf + val_pos, s_ucm, 15u);
    val_pos = (val_pos + 15u + 3u) & ~3u;

    u32 off_cm1 = val_pos;
    for (u32 k = 0u; k < 9u; k++) {
        rs_wr_i32_le(out_buf + val_pos, RS_CM1_STDA[k]);
        rs_wr_i32_le(out_buf + val_pos + 4u, 10000);
        val_pos += 8u;
    }

    u32 off_cm2 = val_pos;
    for (u32 k = 0u; k < 9u; k++) {
        rs_wr_i32_le(out_buf + val_pos, RS_CM2_D65[k]);
        rs_wr_i32_le(out_buf + val_pos + 4u, 10000);
        val_pos += 8u;
    }

    u32 off_neutral = val_pos;
    u32 neut[6] = { 4300u, 10000u, 10000u, 10000u, 6200u, 10000u };
    if (p->as_shot_neutral[1] > 0u && p->as_shot_neutral[3] > 0u && p->as_shot_neutral[5] > 0u) {
        for (u32 k = 0u; k < 6u; k++) neut[k] = p->as_shot_neutral[k];
    }
    for (u32 k = 0u; k < 6u; k++) {
        rs_wr_u32_le(out_buf + val_pos, neut[k]);
        val_pos += 4u;
    }

    u32 off_active = val_pos;
    rs_wr_u32_le(out_buf + val_pos + 0u,  0u);
    rs_wr_u32_le(out_buf + val_pos + 4u,  0u);
    rs_wr_u32_le(out_buf + val_pos + 8u,  p->height);
    rs_wr_u32_le(out_buf + val_pos + 12u, p->width);
    val_pos += 16u;

    /* CinemaDNG 1.4 out-of-line payloads (BaselineExposure, TimeCodes, FrameRate, ReelName) */
    u32 off_base_exp = 0u, off_tc = 0u, off_fps = 0u, off_reel = 0u, reel_cnt = 0u;
    if (is_cdng) {
        i32 be_num = p->baseline_exp_num;
        i32 be_den = (p->baseline_exp_den > 0) ? p->baseline_exp_den : 100;
        off_base_exp = val_pos;
        rs_wr_i32_le(out_buf + val_pos + 0u, be_num);
        rs_wr_i32_le(out_buf + val_pos + 4u, be_den);
        val_pos += 8u;

        off_tc = val_pos;
        rs_copy(out_buf + val_pos, p->timecode_bcd, 8u);
        val_pos += 8u;

        i32 fn = (p->fps_num > 0) ? p->fps_num : RS_CDNG_FPS_NUM_23976;
        i32 fd = (p->fps_den > 0) ? p->fps_den : RS_CDNG_FPS_DEN_23976;
        off_fps = val_pos;
        rs_wr_i32_le(out_buf + val_pos + 0u, fn);
        rs_wr_i32_le(out_buf + val_pos + 4u, fd);
        val_pos += 8u;

        const char *reel = (p->reel_name[0] != '\0') ? p->reel_name : s_default_reel;
        u32 rlen = 0u;
        while (rlen < 31u && reel[rlen] != '\0') rlen++;
        reel_cnt = rlen + 1u; /* Includes NUL terminator per TIFF ASCII spec */
        off_reel = val_pos;
        rs_copy(out_buf + val_pos, reel, rlen);
        out_buf[val_pos + rlen] = 0u;
        val_pos = (val_pos + reel_cnt + 3u) & ~3u;
    }

    u32 pixel_off = (val_pos + 15u) & ~15u;
    if (pixel_off > out_cap) return RS_ERR_BAD_ARG;

    u32 strip_bytes = p->width * p->height * 2u;
    u32 cfa_dim_inline = (2u) | (2u << 16);
    u32 cfa_pat_inline = (u32)p->cfa_pattern[0] | ((u32)p->cfa_pattern[1] << 8)
                       | ((u32)p->cfa_pattern[2] << 16) | ((u32)p->cfa_pattern[3] << 24);
    u32 dng_ver_inline = 1u | (4u << 8) | (0u << 16) | (0u << 24); /* [1, 4, 0, 0] */
    u32 bl = p->black_level ? p->black_level : RS_DEFAULT_BLACK_LEVEL;
    u32 wl = p->white_level ? p->white_level : RS_DEFAULT_WHITE_LEVEL;

    /* Emit ALL IFD0 entries in STRICTLY ASCENDING numerical tag order! */
    u8 *e = out_buf + 10u;
    rs_put_ifd_entry(e, 254u,   4u, 1u,  0u);             e += 12u; /* NewSubfileType = 0 */
    rs_put_ifd_entry(e, 256u,   4u, 1u,  p->width);       e += 12u; /* ImageWidth */
    rs_put_ifd_entry(e, 257u,   4u, 1u,  p->height);      e += 12u; /* ImageLength */
    rs_put_ifd_entry(e, 258u,   3u, 1u,  16u);            e += 12u; /* BitsPerSample = 16 */
    rs_put_ifd_entry(e, 259u,   3u, 1u,  1u);             e += 12u; /* Compression = 1 (Uncompressed) */
    rs_put_ifd_entry(e, 262u,   3u, 1u,  32803u);         e += 12u; /* Photometric = 32803 (CFA) */
    rs_put_ifd_entry(e, 271u,   2u, 5u,  off_make);       e += 12u; /* Make = "Sony" */
    rs_put_ifd_entry(e, 272u,   2u, 10u, off_model);      e += 12u; /* Model = "ILCE-7CM2" */
    rs_put_ifd_entry(e, 273u,   4u, 1u,  pixel_off);      e += 12u; /* StripOffsets */
    rs_put_ifd_entry(e, 274u,   3u, 1u,  1u);             e += 12u; /* Orientation = 1 */
    rs_put_ifd_entry(e, 277u,   3u, 1u,  1u);             e += 12u; /* SamplesPerPixel = 1 */
    rs_put_ifd_entry(e, 278u,   4u, 1u,  p->height);      e += 12u; /* RowsPerStrip */
    rs_put_ifd_entry(e, 279u,   4u, 1u,  strip_bytes);    e += 12u; /* StripByteCounts */
    rs_put_ifd_entry(e, 284u,   3u, 1u,  1u);             e += 12u; /* PlanarConfiguration = 1 */
    rs_put_ifd_entry(e, 33421u, 3u, 2u,  cfa_dim_inline); e += 12u; /* CFARepeatPatternDim = [2,2] */
    rs_put_ifd_entry(e, 33422u, 1u, 4u,  cfa_pat_inline); e += 12u; /* CFAPattern = [0,1,1,2] */
    rs_put_ifd_entry(e, 50706u, 1u, 4u,  dng_ver_inline); e += 12u; /* DNGVersion = [1,4,0,0] */
    rs_put_ifd_entry(e, 50707u, 1u, 4u,  dng_ver_inline); e += 12u; /* DNGBackwardVersion = [1,4,0,0] */
    rs_put_ifd_entry(e, 50708u, 2u, 15u, off_ucm);        e += 12u; /* UniqueCameraModel */
    rs_put_ifd_entry(e, 50714u, 4u, 1u,  bl);             e += 12u; /* BlackLevel */
    rs_put_ifd_entry(e, 50717u, 4u, 1u,  wl);             e += 12u; /* WhiteLevel */
    rs_put_ifd_entry(e, 50721u, 10u,9u,  off_cm1);        e += 12u; /* ColorMatrix1 (StdA) */
    rs_put_ifd_entry(e, 50722u, 10u,9u,  off_cm2);        e += 12u; /* ColorMatrix2 (D65) */
    rs_put_ifd_entry(e, 50728u, 5u, 3u,  off_neutral);    e += 12u; /* AsShotNeutral */
    if (is_cdng) {
        rs_put_ifd_entry(e, 50730u, 10u, 1u, off_base_exp); e += 12u; /* BaselineExposure (0xC62A) */
    }
    rs_put_ifd_entry(e, 50778u, 3u, 1u,  17u);            e += 12u; /* CalibrationIlluminant1 = StdA */
    rs_put_ifd_entry(e, 50779u, 3u, 1u,  21u);            e += 12u; /* CalibrationIlluminant2 = D65 */
    rs_put_ifd_entry(e, 50829u, 4u, 4u,  off_active);     e += 12u; /* ActiveArea = [0,0,H,W] */
    if (is_cdng) {
        rs_put_ifd_entry(e, 51043u, 1u,  8u, off_tc);       e += 12u; /* TimeCodes (0xC763) BYTE[8] */
        rs_put_ifd_entry(e, 51044u, 10u, 1u, off_fps);      e += 12u; /* FrameRate (0xC764) SRATIONAL */
        if (reel_cnt <= 4u) {
            u32 inl = 0u;
            for (u32 k = 0u; k < reel_cnt; k++) inl |= ((u32)out_buf[off_reel + k]) << (8u * k);
            rs_put_ifd_entry(e, 51081u, 2u, reel_cnt, inl); e += 12u; /* ReelName (0xC789) inline */
        } else {
            rs_put_ifd_entry(e, 51081u, 2u, reel_cnt, off_reel); e += 12u; /* ReelName (0xC789) */
        }
    }
    rs_wr_u32_le(e, 0u); /* next_ifd = 0 */

    if (hdr_len_out)   *hdr_len_out = pixel_off;
    if (pixel_off_out) *pixel_off_out = pixel_off;
    return RS_OK;
}

u32 rs_dng_build_header(const struct rs_dng_params *p, u8 *out_buf, u32 out_cap,
                        u32 *hdr_len_out, u32 *pixel_off_out) {
    if (!p) return RS_ERR_BAD_ARG;
    return rs_dng_build_header_impl(p, p->is_cinemadng ? 1u : 0u, out_buf, out_cap, hdr_len_out, pixel_off_out);
}

u32 rs_cdng_build_header(const struct rs_dng_params *p, u8 *out_buf, u32 out_cap,
                         u32 *hdr_len_out, u32 *pixel_off_out) {
    return rs_dng_build_header_impl(p, 1u, out_buf, out_cap, hdr_len_out, pixel_off_out);
}

/* Freestanding pure-integer JSON emitter for Cxxxx_CDNG.JSON sidecar (0 libc snprintf!) */
static void rs_j_app(char *dst, u32 cap, u32 *pos, const char *s) {
    while (*s && (*pos + 1u) < cap) {
        dst[(*pos)++] = *s++;
    }
    if (*pos < cap) dst[*pos] = '\0';
}

static void rs_j_u32(char *dst, u32 cap, u32 *pos, u32 v) {
    char tmp[16];
    u32 n = 0u;
    if (v == 0u) {
        rs_j_app(dst, cap, pos, "0");
        return;
    }
    while (v > 0u && n < 15u) {
        tmp[n++] = (char)('0' + (v % 10u));
        v /= 10u;
    }
    while (n > 0u && (*pos + 1u) < cap) {
        dst[(*pos)++] = tmp[--n];
    }
    if (*pos < cap) dst[*pos] = '\0';
}

u32 rs_cdng_format_sidecar_json(char *out_buf, u32 out_cap,
                                const char *clip_id, const char *reel_name,
                                u32 width, u32 height, u32 frame_count,
                                i32 fps_num, i32 fps_den,
                                const u8 start_bcd[8], const u8 end_bcd[8],
                                u32 black_level, u32 white_level) {
    if (!out_buf || out_cap < 256u || !clip_id || !reel_name || !start_bcd || !end_bcd) return 0u;
    char tc_start[12], tc_end[12];
    rs_smpte_bcd_to_str(start_bcd, tc_start);
    rs_smpte_bcd_to_str(end_bcd, tc_end);

    u32 pos = 0u;
    out_buf[0] = '\0';
    rs_j_app(out_buf, out_cap, &pos, "{\n  \"format\": \"CinemaDNG 1.4\",\n  \"clip_id\": \"");
    rs_j_app(out_buf, out_cap, &pos, clip_id);
    rs_j_app(out_buf, out_cap, &pos, "\",\n  \"reel_name\": \"");
    rs_j_app(out_buf, out_cap, &pos, reel_name);
    rs_j_app(out_buf, out_cap, &pos, "\",\n  \"camera\": \"Sony ILCE-7CM2\",\n  \"sensor\": \"IMX710 14-bit Linear Bayer RGGB\",\n  \"bit_depth\": 14,\n  \"width\": ");
    rs_j_u32(out_buf, out_cap, &pos, width);
    rs_j_app(out_buf, out_cap, &pos, ",\n  \"height\": ");
    rs_j_u32(out_buf, out_cap, &pos, height);
    rs_j_app(out_buf, out_cap, &pos, ",\n  \"frame_count\": ");
    rs_j_u32(out_buf, out_cap, &pos, frame_count);
    rs_j_app(out_buf, out_cap, &pos, ",\n  \"fps_num\": ");
    rs_j_u32(out_buf, out_cap, &pos, (fps_num > 0) ? (u32)fps_num : (u32)RS_CDNG_FPS_NUM_23976);
    rs_j_app(out_buf, out_cap, &pos, ",\n  \"fps_den\": ");
    rs_j_u32(out_buf, out_cap, &pos, (fps_den > 0) ? (u32)fps_den : (u32)RS_CDNG_FPS_DEN_23976);
    rs_j_app(out_buf, out_cap, &pos, ",\n  \"start_tc\": \"");
    rs_j_app(out_buf, out_cap, &pos, tc_start);
    rs_j_app(out_buf, out_cap, &pos, "\",\n  \"end_tc\": \"");
    rs_j_app(out_buf, out_cap, &pos, tc_end);
    rs_j_app(out_buf, out_cap, &pos, "\",\n  \"black_level\": ");
    rs_j_u32(out_buf, out_cap, &pos, black_level ? black_level : RS_DEFAULT_BLACK_LEVEL);
    rs_j_app(out_buf, out_cap, &pos, ",\n  \"white_level\": ");
    rs_j_u32(out_buf, out_cap, &pos, white_level ? white_level : RS_DEFAULT_WHITE_LEVEL);
    rs_j_app(out_buf, out_cap, &pos, ",\n  \"dng_tags\": ");
    rs_j_u32(out_buf, out_cap, &pos, RS_CDNG_TAG_COUNT);
    rs_j_app(out_buf, out_cap, &pos, "\n}\n");
    return pos;
}

/* =========================================================================
 * 5. Bounded-Scratch Streaming Memory Burst Stacker & CinemaDNG Frame Builder
 * ========================================================================= */

u64 rs_stack_scratch_bytes(u32 width, u32 band_rows) {
    u64 band_px  = (u64)width * (u64)band_rows;
    u64 acc_sz   = (band_px * 4ULL + 63ULL) & ~63ULL;
    u64 out_sz   = (band_px * 2ULL + 63ULL) & ~63ULL;
    u64 patch_sz = (u64)RS_ALIGN_PATCH_MAX * (u64)RS_ALIGN_PATCH_MAX * 2ULL;
    return acc_sz + out_sz + 2ULL * patch_sz + 4096ULL;
}

u32 rs_stack_memory_burst_to_dng(const u8 *const *arw_bufs, const u32 *arw_lens, u32 n_frames,
                                 u32 do_align, void *scratch, u64 scratch_bytes,
                                 u8 *dng_out, u32 dng_cap, u32 *dng_len_out,
                                 struct rs_shift *shifts_out) {
    if (!arw_bufs || !arw_lens || !scratch || !dng_out || !dng_len_out) return RS_ERR_BAD_ARG;
    if (n_frames == 0u || n_frames > RS_MAX_FRAMES) return RS_ERR_BAD_ARG;

    struct rs_arw_info infos[RS_MAX_FRAMES];
    u32 rc = rs_arw_parse_header(arw_bufs[0], arw_lens[0], (u64)arw_lens[0], &infos[0]);
    if (rc != RS_OK) return rc;

    u32 w = infos[0].width;
    u32 h = infos[0].height;
    u32 band_rows = (h < RS_BAND_ROWS) ? h : RS_BAND_ROWS;
    band_rows &= ~1u;
    if (band_rows < 2u) band_rows = 2u;

    if (scratch_bytes < rs_stack_scratch_bytes(w, band_rows)) return RS_ERR_MMAP_FAIL;

    for (u32 f = 1u; f < n_frames; f++) {
        rc = rs_arw_parse_header(arw_bufs[f], arw_lens[f], (u64)arw_lens[f], &infos[f]);
        if (rc != RS_OK) return rc;
        if (infos[f].width != w || infos[f].height != h) return RS_ERR_DIM_MISMATCH;
    }

    u8 *base = (u8 *)scratch;
    u64 band_px = (u64)w * (u64)band_rows;
    u64 acc_sz  = (band_px * 4ULL + 63ULL) & ~63ULL;
    u64 out_sz  = (band_px * 2ULL + 63ULL) & ~63ULL;
    u64 pat_sz  = (u64)RS_ALIGN_PATCH_MAX * (u64)RS_ALIGN_PATCH_MAX * 2ULL;

    u32 *acc_band  = (u32 *)base;
    u16 *out_band  = (u16 *)(base + acc_sz);
    u16 *ref_patch = (u16 *)(base + acc_sz + out_sz);
    u16 *cur_patch = (u16 *)(base + acc_sz + out_sz + pat_sz);

    struct rs_shift shifts[RS_MAX_FRAMES];
    for (u32 f = 0u; f < n_frames; f++) {
        shifts[f].dx = 0; shifts[f].dy = 0; shifts[f].min_sad = 0ULL;
    }
    if (do_align && n_frames > 1u && w >= 48u && h >= 48u) {
        u32 pw = w / 2u; if (pw > RS_ALIGN_PATCH_MAX) pw = RS_ALIGN_PATCH_MAX;
        u32 ph = h / 2u; if (ph > RS_ALIGN_PATCH_MAX) ph = RS_ALIGN_PATCH_MAX;
        u32 x0 = ((w - pw * 2u) / 2u) & ~1u;
        u32 y0 = ((h - ph * 2u) / 2u) & ~1u;
        const u16 *p0 = (const u16 *)(arw_bufs[0] + infos[0].strip_offset);
        (void)rs_extract_superpixel_patch(p0, w, h, x0, y0, pw, ph, ref_patch);
        for (u32 f = 1u; f < n_frames; f++) {
            const u16 *pf = (const u16 *)(arw_bufs[f] + infos[f].strip_offset);
            (void)rs_extract_superpixel_patch(pf, w, h, x0, y0, pw, ph, cur_patch);
            shifts[f] = rs_estimate_bayer_shift(ref_patch, cur_patch, pw, ph, RS_ALIGN_MAX_SUPER);
        }
    }
    if (shifts_out) {
        for (u32 f = 0u; f < n_frames; f++) shifts_out[f] = shifts[f];
    }

    struct rs_dng_params dp;
    rs_zero(&dp, (u32)sizeof(dp));
    dp.width       = w;
    dp.height      = h;
    dp.black_level = infos[0].black_level;
    dp.white_level = infos[0].white_level;
    for (u32 k = 0u; k < 4u; k++) dp.cfa_pattern[k] = infos[0].cfa_pattern[k];
    if (infos[0].has_neutral) {
        for (u32 k = 0u; k < 6u; k++) dp.as_shot_neutral[k] = infos[0].as_shot_neutral[k];
    }

    u32 hdr_len = 0u, pix_off = 0u;
    rc = rs_dng_build_header(&dp, dng_out, dng_cap, &hdr_len, &pix_off);
    if (rc != RS_OK) return rc;
    u64 need_dng = (u64)pix_off + (u64)w * (u64)h * 2ULL;
    if (need_dng > (u64)dng_cap) return RS_ERR_IO_FAIL;

    u16 *dng_pix = (u16 *)(dng_out + pix_off);
    for (u32 y0 = 0u; y0 < h; y0 += band_rows) {
        u32 bh = (y0 + band_rows <= h) ? band_rows : (h - y0);
        u32 bpx = bh * w;
        rs_zero(acc_band, bpx * 4u);

        for (u32 f = 0u; f < n_frames; f++) {
            const u16 *src_img = (const u16 *)(arw_bufs[f] + infos[f].strip_offset);
            i32 dx = shifts[f].dx & ~1;
            i32 dy = shifts[f].dy & ~1;
            for (u32 r = 0u; r < bh; r++) {
                u32 out_y = y0 + r;
                i32 sy = (i32)out_y + dy;
                if (sy < 0) sy = (i32)(out_y & 1u);
                else if (sy >= (i32)h) sy = (i32)((h - 2u) + (out_y & 1u));
                const u16 *srow = src_img + (u32)sy * w;
                rs_neon_accum_row_shifted(acc_band + r * w, srow, w, dx);
            }
        }

        rs_neon_finalize_div_u32_to_u16(out_band, acc_band, bpx, n_frames);
        rs_copy(dng_pix + (u64)y0 * (u64)w, out_band, bpx * 2u);
    }

    *dng_len_out = (u32)need_dng;
    return RS_OK;
}

/* Pure-memory lossless 14-bit .ARW -> 31-tag CinemaDNG 1.4 frame converter */
u32 rs_arw_memory_to_cdng_frame(const u8 *arw_buf, u32 arw_len,
                                u32 frame_idx, i32 fps_num, i32 fps_den, u32 timebase,
                                const char *reel_name,
                                u8 *dng_out, u32 dng_cap, u32 *dng_len_out) {
    if (!arw_buf || !dng_out || !dng_len_out) return RS_ERR_BAD_ARG;
    struct rs_arw_info info;
    u32 rc = rs_arw_parse_header(arw_buf, arw_len, (u64)arw_len, &info);
    if (rc != RS_OK) return rc;

    struct rs_dng_params dp;
    rs_zero(&dp, (u32)sizeof(dp));
    dp.width            = info.width;
    dp.height           = info.height;
    dp.black_level      = info.black_level;
    dp.white_level      = info.white_level;
    dp.is_cinemadng     = 1u;
    dp.baseline_exp_num = 0;
    dp.baseline_exp_den = 100;
    dp.fps_num          = (fps_num > 0) ? fps_num : RS_CDNG_FPS_NUM_23976;
    dp.fps_den          = (fps_den > 0) ? fps_den : RS_CDNG_FPS_DEN_23976;
    for (u32 k = 0u; k < 4u; k++) dp.cfa_pattern[k] = info.cfa_pattern[k];
    if (info.has_neutral) {
        for (u32 k = 0u; k < 6u; k++) dp.as_shot_neutral[k] = info.as_shot_neutral[k];
    }
    rs_smpte_frames_to_bcd(frame_idx, timebase ? timebase : RS_CDNG_TB_24, 0u, dp.timecode_bcd);
    if (reel_name && reel_name[0]) {
        u32 k = 0u;
        while (k < 31u && reel_name[k]) { dp.reel_name[k] = reel_name[k]; k++; }
        dp.reel_name[k] = '\0';
    }

    u32 hdr_len = 0u, pix_off = 0u;
    rc = rs_cdng_build_header(&dp, dng_out, dng_cap, &hdr_len, &pix_off);
    if (rc != RS_OK) return rc;
    u64 need = (u64)pix_off + (u64)info.width * (u64)info.height * 2ULL;
    if (need > (u64)dng_cap) return RS_ERR_IO_FAIL;

    const u16 *src_px = (const u16 *)(arw_buf + info.strip_offset);
    u16 *dst_px = (u16 *)(dng_out + pix_off);
    rs_neon_clamp14_copy_u16(dst_px, src_px, info.width * info.height);
    *dng_len_out = (u32)need;
    return RS_OK;
}

/* =========================================================================
 * 6. Menu-Safe Capture Guard (Defer Until Menu Exits + Auto-Cancel on Menu)
 * ========================================================================= */

int rs_is_liveview_sid(u32 sid) {
    if (sid >= 32u) return 0;
    return (((1u << sid) & (RS_LCD_SID_MASK | RS_EVF_SID_MASK)) != 0u) ? 1 : 0;
}

int rs_is_shooting_screen(u32 sid) {
    if (sid < 32u) {
        u32 bit = 1u << sid;
        return ((bit & (RS_LCD_SID_MASK | RS_EVF_SID_MASK | RS_MAG_SID_MASK)) != 0u) ? 1 : 0;
    }
    if (sid == 225u || sid == 226u || sid == 0x343u) return 1;
    return 0;
}

u32 rs_resolve_scrmgr_top_sid(const volatile u64 *view9,
                              const volatile u64 *ctrl3,
                              const volatile u32 *sid3) {
    if (!view9 || !ctrl3 || !sid3) return 0x4B7u;
    if (ctrl3[2] != 0ULL || view9[6] != 0ULL || view9[7] != 0ULL || view9[8] != 0ULL) {
        u32 s2 = sid3[2];
        return (s2 < 0x4B7u && !rs_is_liveview_sid(s2)) ? s2 : 0x4B7u;
    }
    if (ctrl3[1] != 0ULL || view9[3] != 0ULL || view9[4] != 0ULL || view9[5] != 0ULL) {
        u32 s1 = sid3[1];
        return (s1 < 0x4B7u && !rs_is_liveview_sid(s1)) ? s1 : 0x31Au;
    }
    if (view9[2] != 0ULL || view9[1] != 0ULL) {
        u32 s0 = sid3[0];
        return (s0 < 0x4B7u && !rs_is_liveview_sid(s0)) ? s0 : 0x2E1u;
    }
    if (ctrl3[0] != 0ULL) {
        return sid3[0];
    }
    return 0x4B7u;
}

void rs_guard_init(struct rs_capture_guard *g, u32 target_frames) {
    if (!g) return;
    rs_zero(g, (u32)sizeof(*g));
    g->state = RS_GUARD_WAIT_EXIT;
    g->target_frames = target_frames;
}

u32 rs_guard_tick_wait(struct rs_capture_guard *g, u32 cur_sid, u32 cancel_req) {
    if (!g) return RS_GUARD_ABORT_CANCEL;
    g->last_sid = cur_sid;
    if (cancel_req) {
        g->state = RS_GUARD_ABORT_CANCEL;
        return g->state;
    }
    if (g->state != RS_GUARD_WAIT_EXIT && g->state != RS_GUARD_SETTLING) return g->state;

    if (rs_is_shooting_screen(cur_sid)) {
        g->state = RS_GUARD_SETTLING;
        g->settle_ticks++;
        if (g->settle_ticks >= RS_GUARD_SETTLE_TICKS) {
            g->state = RS_GUARD_READY;
        }
    } else {
        g->state = RS_GUARD_WAIT_EXIT;
        g->settle_ticks = 0u;
        g->wait_ticks++;
        g->defer_events++;
        if (g->wait_ticks >= RS_GUARD_WAIT_MAX) {
            g->state = RS_GUARD_ABORT_MENU;
            g->menu_abort_events++;
        }
    }
    return g->state;
}

u32 rs_guard_check_before_shot(struct rs_capture_guard *g, u32 cur_sid, u32 cancel_req) {
    if (!g) return RS_GUARD_ABORT_CANCEL;
    g->last_sid = cur_sid;
    if (cancel_req) {
        g->state = RS_GUARD_ABORT_CANCEL;
        return g->state;
    }
    if (!rs_is_shooting_screen(cur_sid)) {
        g->state = RS_GUARD_ABORT_MENU;
        g->menu_abort_events++;
        return g->state;
    }
    g->frames_fired++;
    return RS_GUARD_READY;
}
