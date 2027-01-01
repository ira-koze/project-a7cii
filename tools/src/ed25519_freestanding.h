/*
 * ed25519_freestanding.h — Pure Freestanding C11 Integer SHA-256, SHA-512 & RFC 8032 Ed25519
 * Target: Sony ILCE-7CM2 (a7C II, Ver. 2.01, ARMv8.0-A Cortex-A53) & Host Unit Tests
 *
 * Strictly freestanding PIC-safe invariants:
 *   - 0 libc calls, 0 heap allocations, 0 floating-point / SIMD instructions or registers
 *   - 0 R_AARCH64_ABS64 / R_AARCH64_RELATIVE data relocations (no pointer tables)
 *   - 0 ADRP, 0 ARMv8.1 LSE, 0 signed-shift undefined behavior
 *   - Strict RFC 8032 Section 5.1.7 verification: rejects S >= L, y >= 2^255-19, x == 0 with sign=1
 *
 * SPDX-License-Identifier: GPL-3.0-only
 */
#ifndef A7CII_ED25519_FREESTANDING_H
#define A7CII_ED25519_FREESTANDING_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#ifndef HOST_TEST
#define ED_NOINLINE __attribute__((noinline))
#else
#define ED_NOINLINE
#endif

/* -------------------------------------------------------------------------
 * Freestanding byte helpers (no libc memcpy/memset calls emitted)
 * ------------------------------------------------------------------------- */
static inline void ed_zero(void *dst, size_t n) {
    uint8_t *p = (uint8_t *)dst;
    for (size_t i = 0u; i < n; ++i) p[i] = 0u;
}

static inline void ed_wipe(void *dst, size_t n) {
    volatile uint8_t *p = (volatile uint8_t *)dst;
    for (size_t i = 0u; i < n; ++i) p[i] = 0u;
}

static inline void ed_copy(void *dst, const void *src, size_t n) {
    uint8_t *d = (uint8_t *)dst;
    const uint8_t *s = (const uint8_t *)src;
    for (size_t i = 0u; i < n; ++i) d[i] = s[i];
}

static inline int ed_ct_eq(const uint8_t *a, const uint8_t *b, size_t n) {
    uint32_t diff = 0u;
    for (size_t i = 0u; i < n; ++i) diff |= (uint32_t)(a[i] ^ b[i]);
    return (diff == 0u) ? 1 : 0;
}

static inline uint32_t ed_rotr32(uint32_t x, uint32_t r) {
    return (x >> r) | (x << (32u - r));
}

static inline uint64_t ed_rotr64(uint64_t x, uint32_t r) {
    return (x >> r) | (x << (64u - r));
}

static inline uint32_t ed_be32(const uint8_t *p) {
    return ((uint32_t)p[0] << 24u) | ((uint32_t)p[1] << 16u) |
           ((uint32_t)p[2] << 8u)  |  (uint32_t)p[3];
}

static inline void ed_put_be32(uint8_t *p, uint32_t v) {
    p[0] = (uint8_t)((v >> 24u) & 0xFFu);
    p[1] = (uint8_t)((v >> 16u) & 0xFFu);
    p[2] = (uint8_t)((v >> 8u)  & 0xFFu);
    p[3] = (uint8_t)( v         & 0xFFu);
}

static inline uint64_t ed_be64(const uint8_t *p) {
    return ((uint64_t)ed_be32(p) << 32u) | (uint64_t)ed_be32(p + 4u);
}

static inline void ed_put_be64(uint8_t *p, uint64_t v) {
    ed_put_be32(p,      (uint32_t)(v >> 32u));
    ed_put_be32(p + 4u, (uint32_t)(v & 0xFFFFFFFFULL));
}

/* UB-free arithmetic right shifts for signed 64-bit integers */
static inline int64_t ed_asr16(int64_t x) {
    return (x < 0) ? ~((~x) >> 16) : (x >> 16);
}

static inline int64_t ed_asr8(int64_t x) {
    return (x < 0) ? ~((~x) >> 8) : (x >> 8);
}

static inline int64_t ed_asr4(int64_t x) {
    return (x < 0) ? ~((~x) >> 4) : (x >> 4);
}

/* =========================================================================
 * FIPS 180-4 Streaming SHA-256 (64-bit byte counter -> supports multi-GB files)
 * ========================================================================= */
typedef struct {
    uint32_t h[8];
    uint64_t total_bytes;
    uint32_t buf_len;
    uint8_t  buf[64];
} ed_sha256_ctx;

static ED_NOINLINE void ed_sha256_compress(uint32_t h[8], const uint8_t blk[64]) {
    static const uint32_t k256[64] = {
        0x428a2f98u, 0x71374491u, 0xb5c0fbcfu, 0xe9b5dba5u,
        0x3956c25bu, 0x59f111f1u, 0x923f82a4u, 0xab1c5ed5u,
        0xd807aa98u, 0x12835b01u, 0x243185beu, 0x550c7dc3u,
        0x72be5d74u, 0x80deb1feu, 0x9bdc06a7u, 0xc19bf174u,
        0xe49b69c1u, 0xefbe4786u, 0x0fc19dc6u, 0x240ca1ccu,
        0x2de92c6fu, 0x4a7484aau, 0x5cb0a9dcu, 0x76f988dau,
        0x983e5152u, 0xa831c66du, 0xb00327c8u, 0xbf597fc7u,
        0xc6e00bf3u, 0xd5a79147u, 0x06ca6351u, 0x14292967u,
        0x27b70a85u, 0x2e1b2138u, 0x4d2c6dfcu, 0x53380d13u,
        0x650a7354u, 0x766a0abbu, 0x81c2c92eu, 0x92722c85u,
        0xa2bfe8a1u, 0xa81a664bu, 0xc24b8b70u, 0xc76c51a3u,
        0xd192e819u, 0xd6990624u, 0xf40e3585u, 0x106aa070u,
        0x19a4c116u, 0x1e376c08u, 0x2748774cu, 0x34b0bcb5u,
        0x391c0cb3u, 0x4ed8aa4au, 0x5b9cca4fu, 0x682e6ff3u,
        0x748f82eeu, 0x78a5636fu, 0x84c87814u, 0x8cc70208u,
        0x90befffau, 0xa4506cebu, 0xbef9a3f7u, 0xc67178f2u
    };
    uint32_t w[64];
    for (uint32_t i = 0u; i < 16u; ++i) w[i] = ed_be32(blk + i * 4u);
    for (uint32_t i = 16u; i < 64u; ++i) {
        uint32_t s0 = ed_rotr32(w[i - 15u], 7u) ^ ed_rotr32(w[i - 15u], 18u) ^ (w[i - 15u] >> 3u);
        uint32_t s1 = ed_rotr32(w[i - 2u], 17u) ^ ed_rotr32(w[i - 2u], 19u) ^ (w[i - 2u] >> 10u);
        w[i] = w[i - 16u] + s0 + w[i - 7u] + s1;
    }
    uint32_t a = h[0], b = h[1], c = h[2], d = h[3];
    uint32_t e = h[4], f = h[5], g = h[6], hh = h[7];
    for (uint32_t i = 0u; i < 64u; ++i) {
        uint32_t S1 = ed_rotr32(e, 6u) ^ ed_rotr32(e, 11u) ^ ed_rotr32(e, 25u);
        uint32_t ch = (e & f) ^ ((~e) & g);
        uint32_t t1 = hh + S1 + ch + k256[i] + w[i];
        uint32_t S0 = ed_rotr32(a, 2u) ^ ed_rotr32(a, 13u) ^ ed_rotr32(a, 22u);
        uint32_t mj = (a & b) ^ (a & c) ^ (b & c);
        uint32_t t2 = S0 + mj;
        hh = g; g = f; f = e; e = d + t1;
        d = c; c = b; b = a; a = t1 + t2;
    }
    h[0] += a; h[1] += b; h[2] += c; h[3] += d;
    h[4] += e; h[5] += f; h[6] += g; h[7] += hh;
}

static ED_NOINLINE void ed_sha256_init(ed_sha256_ctx *ctx) {
    ctx->h[0] = 0x6a09e667u; ctx->h[1] = 0xbb67ae85u;
    ctx->h[2] = 0x3c6ef372u; ctx->h[3] = 0xa54ff53au;
    ctx->h[4] = 0x510e527fu; ctx->h[5] = 0x9b05688cu;
    ctx->h[6] = 0x1f83d9abu; ctx->h[7] = 0x5be0cd19u;
    ctx->total_bytes = 0ULL;
    ctx->buf_len = 0u;
}

static ED_NOINLINE void ed_sha256_update(ed_sha256_ctx *ctx, const uint8_t *data, size_t len) {
    if (!data || len == 0u) return;
    ctx->total_bytes += (uint64_t)len;
    size_t pos = 0u;
    if (ctx->buf_len > 0u) {
        size_t take = 64u - (size_t)ctx->buf_len;
        if (take > len) take = len;
        ed_copy(ctx->buf + ctx->buf_len, data, take);
        ctx->buf_len += (uint32_t)take;
        pos += take;
        if (ctx->buf_len == 64u) {
            ed_sha256_compress(ctx->h, ctx->buf);
            ctx->buf_len = 0u;
        }
    }
    while (pos + 64u <= len) {
        ed_sha256_compress(ctx->h, data + pos);
        pos += 64u;
    }
    if (pos < len) {
        size_t rem = len - pos;
        ed_copy(ctx->buf, data + pos, rem);
        ctx->buf_len = (uint32_t)rem;
    }
}

static ED_NOINLINE void ed_sha256_final(ed_sha256_ctx *ctx, uint8_t out[32]) {
    uint64_t bit_len = ctx->total_bytes << 3u;
    ctx->buf[ctx->buf_len++] = 0x80u;
    if (ctx->buf_len > 56u) {
        while (ctx->buf_len < 64u) ctx->buf[ctx->buf_len++] = 0u;
        ed_sha256_compress(ctx->h, ctx->buf);
        ctx->buf_len = 0u;
    }
    while (ctx->buf_len < 56u) ctx->buf[ctx->buf_len++] = 0u;
    ed_put_be64(ctx->buf + 56u, bit_len);
    ed_sha256_compress(ctx->h, ctx->buf);
    for (uint32_t i = 0u; i < 8u; ++i) ed_put_be32(out + i * 4u, ctx->h[i]);
    ed_wipe(ctx, sizeof(*ctx));
}

static inline void ed_sha256(const uint8_t *data, size_t len, uint8_t out[32]) {
    ed_sha256_ctx ctx;
    ed_sha256_init(&ctx);
    ed_sha256_update(&ctx, data, len);
    ed_sha256_final(&ctx, out);
}

/* =========================================================================
 * FIPS 180-4 Streaming SHA-512 (required by RFC 8032 Ed25519)
 * ========================================================================= */
typedef struct {
    uint64_t h[8];
    uint64_t total_lo;
    uint64_t total_hi;
    uint32_t buf_len;
    uint8_t  buf[128];
} ed_sha512_ctx;

static ED_NOINLINE void ed_sha512_compress(uint64_t h[8], const uint8_t blk[128]) {
    static const uint64_t k512[80] = {
        0x428a2f98d728ae22ULL, 0x7137449123ef65cdULL, 0xb5c0fbcfec4d3b2fULL, 0xe9b5dba58189dbbcULL,
        0x3956c25bf348b538ULL, 0x59f111f1b605d019ULL, 0x923f82a4af194f9bULL, 0xab1c5ed5da6d8118ULL,
        0xd807aa98a3030242ULL, 0x12835b0145706fbeULL, 0x243185be4ee4b28cULL, 0x550c7dc3d5ffb4e2ULL,
        0x72be5d74f27b896fULL, 0x80deb1fe3b1696b1ULL, 0x9bdc06a725c71235ULL, 0xc19bf174cf692694ULL,
        0xe49b69c19ef14ad2ULL, 0xefbe4786384f25e3ULL, 0x0fc19dc68b8cd5b5ULL, 0x240ca1cc77ac9c65ULL,
        0x2de92c6f592b0275ULL, 0x4a7484aa6ea6e483ULL, 0x5cb0a9dcbd41fbd4ULL, 0x76f988da831153b5ULL,
        0x983e5152ee66dfabULL, 0xa831c66d2db43210ULL, 0xb00327c898fb213fULL, 0xbf597fc7beef0ee4ULL,
        0xc6e00bf33da88fc2ULL, 0xd5a79147930aa725ULL, 0x06ca6351e003826fULL, 0x142929670a0e6e70ULL,
        0x27b70a8546d22ffcULL, 0x2e1b21385c26c926ULL, 0x4d2c6dfc5ac42aedULL, 0x53380d139d95b3dfULL,
        0x650a73548baf63deULL, 0x766a0abb3c77b2a8ULL, 0x81c2c92e47edaee6ULL, 0x92722c851482353bULL,
        0xa2bfe8a14cf10364ULL, 0xa81a664bbc423001ULL, 0xc24b8b70d0f89791ULL, 0xc76c51a30654be30ULL,
        0xd192e819d6ef5218ULL, 0xd69906245565a910ULL, 0xf40e35855771202aULL, 0x106aa07032bbd1b8ULL,
        0x19a4c116b8d2d0c8ULL, 0x1e376c085141ab53ULL, 0x2748774cdf8eeb99ULL, 0x34b0bcb5e19b48a8ULL,
        0x391c0cb3c5c95a63ULL, 0x4ed8aa4ae3418acbULL, 0x5b9cca4f7763e373ULL, 0x682e6ff3d6b2b8a3ULL,
        0x748f82ee5defb2fcULL, 0x78a5636f43172f60ULL, 0x84c87814a1f0ab72ULL, 0x8cc702081a6439ecULL,
        0x90befffa23631e28ULL, 0xa4506cebde82bde9ULL, 0xbef9a3f7b2c67915ULL, 0xc67178f2e372532bULL,
        0xca273eceea26619cULL, 0xd186b8c721c0c207ULL, 0xeada7dd6cde0eb1eULL, 0xf57d4f7fee6ed178ULL,
        0x06f067aa72176fbaULL, 0x0a637dc5a2c898a6ULL, 0x113f9804bef90daeULL, 0x1b710b35131c471bULL,
        0x28db77f523047d84ULL, 0x32caab7b40c72493ULL, 0x3c9ebe0a15c9bebcULL, 0x431d67c49c100d4cULL,
        0x4cc5d4becb3e42b6ULL, 0x597f299cfc657e2aULL, 0x5fcb6fab3ad6faecULL, 0x6c44198c4a475817ULL
    };
    uint64_t w[80];
    for (uint32_t i = 0u; i < 16u; ++i) w[i] = ed_be64(blk + i * 8u);
    for (uint32_t i = 16u; i < 80u; ++i) {
        uint64_t s0 = ed_rotr64(w[i - 15u], 1u)  ^ ed_rotr64(w[i - 15u], 8u)  ^ (w[i - 15u] >> 7u);
        uint64_t s1 = ed_rotr64(w[i - 2u], 19u)  ^ ed_rotr64(w[i - 2u], 61u)  ^ (w[i - 2u] >> 6u);
        w[i] = w[i - 16u] + s0 + w[i - 7u] + s1;
    }
    uint64_t a = h[0], b = h[1], c = h[2], d = h[3];
    uint64_t e = h[4], f = h[5], g = h[6], hh = h[7];
    for (uint32_t i = 0u; i < 80u; ++i) {
        uint64_t S1 = ed_rotr64(e, 14u) ^ ed_rotr64(e, 18u) ^ ed_rotr64(e, 41u);
        uint64_t ch = (e & f) ^ ((~e) & g);
        uint64_t t1 = hh + S1 + ch + k512[i] + w[i];
        uint64_t S0 = ed_rotr64(a, 28u) ^ ed_rotr64(a, 34u) ^ ed_rotr64(a, 39u);
        uint64_t mj = (a & b) ^ (a & c) ^ (b & c);
        uint64_t t2 = S0 + mj;
        hh = g; g = f; f = e; e = d + t1;
        d = c; c = b; b = a; a = t1 + t2;
    }
    h[0] += a; h[1] += b; h[2] += c; h[3] += d;
    h[4] += e; h[5] += f; h[6] += g; h[7] += hh;
}

static ED_NOINLINE void ed_sha512_init(ed_sha512_ctx *ctx) {
    ctx->h[0] = 0x6a09e667f3bcc908ULL; ctx->h[1] = 0xbb67ae8584caa73bULL;
    ctx->h[2] = 0x3c6ef372fe94f82bULL; ctx->h[3] = 0xa54ff53a5f1d36f1ULL;
    ctx->h[4] = 0x510e527fade682d1ULL; ctx->h[5] = 0x9b05688c2b3e6c1fULL;
    ctx->h[6] = 0x1f83d9abfb41bd6bULL; ctx->h[7] = 0x5be0cd19137e2179ULL;
    ctx->total_lo = 0ULL;
    ctx->total_hi = 0ULL;
    ctx->buf_len  = 0u;
}

static ED_NOINLINE void ed_sha512_update(ed_sha512_ctx *ctx, const uint8_t *data, size_t len) {
    if (!data || len == 0u) return;
    uint64_t prev = ctx->total_lo;
    ctx->total_lo += (uint64_t)len;
    if (ctx->total_lo < prev) ctx->total_hi++;
    size_t pos = 0u;
    if (ctx->buf_len > 0u) {
        size_t take = 128u - (size_t)ctx->buf_len;
        if (take > len) take = len;
        ed_copy(ctx->buf + ctx->buf_len, data, take);
        ctx->buf_len += (uint32_t)take;
        pos += take;
        if (ctx->buf_len == 128u) {
            ed_sha512_compress(ctx->h, ctx->buf);
            ctx->buf_len = 0u;
        }
    }
    while (pos + 128u <= len) {
        ed_sha512_compress(ctx->h, data + pos);
        pos += 128u;
    }
    if (pos < len) {
        size_t rem = len - pos;
        ed_copy(ctx->buf, data + pos, rem);
        ctx->buf_len = (uint32_t)rem;
    }
}

static ED_NOINLINE void ed_sha512_final(ed_sha512_ctx *ctx, uint8_t out[64]) {
    uint64_t bits_hi = (ctx->total_hi << 3u) | (ctx->total_lo >> 61u);
    uint64_t bits_lo = ctx->total_lo << 3u;
    ctx->buf[ctx->buf_len++] = 0x80u;
    if (ctx->buf_len > 112u) {
        while (ctx->buf_len < 128u) ctx->buf[ctx->buf_len++] = 0u;
        ed_sha512_compress(ctx->h, ctx->buf);
        ctx->buf_len = 0u;
    }
    while (ctx->buf_len < 112u) ctx->buf[ctx->buf_len++] = 0u;
    ed_put_be64(ctx->buf + 112u, bits_hi);
    ed_put_be64(ctx->buf + 120u, bits_lo);
    ed_sha512_compress(ctx->h, ctx->buf);
    for (uint32_t i = 0u; i < 8u; ++i) ed_put_be64(out + i * 8u, ctx->h[i]);
    ed_wipe(ctx, sizeof(*ctx));
}

static inline void ed_sha512(const uint8_t *data, size_t len, uint8_t out[64]) {
    ed_sha512_ctx ctx;
    ed_sha512_init(&ctx);
    ed_sha512_update(&ctx, data, len);
    ed_sha512_final(&ctx, out);
}

/* =========================================================================
 * RFC 8032 Ed25519 — 64-bit Integer Field Arithmetic mod (2^255 - 19)
 * Radix-2^16 signed 64-bit limbs (ed_gf = int64_t[16]), 0 FP/SIMD, 0 libc
 * ========================================================================= */
typedef int64_t ed_gf[16];

static inline void ed_gf_zero(ed_gf o) {
    for (uint32_t i = 0u; i < 16u; ++i) o[i] = 0;
}

static inline void ed_gf_one(ed_gf o) {
    o[0] = 1;
    for (uint32_t i = 1u; i < 16u; ++i) o[i] = 0;
}

static inline void ed_gf_copy(ed_gf o, const ed_gf a) {
    for (uint32_t i = 0u; i < 16u; ++i) o[i] = a[i];
}

static inline void ed_gf_load_u16(ed_gf o, const uint16_t c[16]) {
    for (uint32_t i = 0u; i < 16u; ++i) o[i] = (int64_t)c[i];
}

static inline void ed_gf_add(ed_gf o, const ed_gf a, const ed_gf b) {
    for (uint32_t i = 0u; i < 16u; ++i) o[i] = a[i] + b[i];
}

static inline void ed_gf_sub(ed_gf o, const ed_gf a, const ed_gf b) {
    for (uint32_t i = 0u; i < 16u; ++i) o[i] = a[i] - b[i];
}

static ED_NOINLINE void ed_car25519(ed_gf o) {
    for (uint32_t i = 0u; i < 16u; ++i) {
        o[i] += 65536LL;
        int64_t c = ed_asr16(o[i]);
        if (i < 15u) {
            o[i + 1u] += c - 1;
        } else {
            o[0] += 38 * (c - 1);
        }
        o[i] -= (int64_t)((uint64_t)c << 16u);
    }
}

static ED_NOINLINE void ed_gf_mul(ed_gf o, const ed_gf a, const ed_gf b) {
    int64_t t[31];
    for (uint32_t i = 0u; i < 31u; ++i) t[i] = 0;
    for (uint32_t i = 0u; i < 16u; ++i) {
        for (uint32_t j = 0u; j < 16u; ++j) {
            t[i + j] += a[i] * b[j];
        }
    }
    for (uint32_t i = 0u; i < 15u; ++i) t[i] += 38 * t[i + 16u];
    for (uint32_t i = 0u; i < 16u; ++i) o[i] = t[i];
    ed_car25519(o);
    ed_car25519(o);
}

static inline void ed_gf_sq(ed_gf o, const ed_gf a) {
    ed_gf_mul(o, a, a);
}

static ED_NOINLINE void ed_sel25519(ed_gf p, ed_gf q, int b) {
    int64_t c = -(int64_t)(b & 1);
    for (uint32_t i = 0u; i < 16u; ++i) {
        int64_t t = c & (p[i] ^ q[i]);
        p[i] ^= t;
        q[i] ^= t;
    }
}

static ED_NOINLINE void ed_pack25519(uint8_t o[32], const ed_gf n) {
    ed_gf t, m;
    for (uint32_t i = 0u; i < 16u; ++i) t[i] = n[i];
    ed_car25519(t);
    ed_car25519(t);
    ed_car25519(t);
    for (uint32_t j = 0u; j < 2u; ++j) {
        m[0] = t[0] - 0xffed;
        for (uint32_t i = 1u; i < 15u; ++i) {
            m[i] = t[i] - 0xffff - ((m[i - 1u] >> 16) & 1);
            m[i - 1u] &= 0xffff;
        }
        m[15] = t[15] - 0x7fff - ((m[14] >> 16) & 1);
        int b = (int)((m[15] >> 16) & 1);
        m[14] &= 0xffff;
        ed_sel25519(t, m, 1 - b);
    }
    for (uint32_t i = 0u; i < 16u; ++i) {
        o[2u * i]      = (uint8_t)(t[i] & 0xff);
        o[2u * i + 1u] = (uint8_t)((t[i] >> 8) & 0xff);
    }
}

static inline int ed_neq25519(const ed_gf a, const ed_gf b) {
    uint8_t c[32], d[32];
    ed_pack25519(c, a);
    ed_pack25519(d, b);
    return ed_ct_eq(c, d, 32u) ? 0 : 1;
}

static inline uint8_t ed_par25519(const ed_gf a) {
    uint8_t d[32];
    ed_pack25519(d, a);
    return (uint8_t)(d[0] & 1u);
}

static ED_NOINLINE void ed_unpack25519(ed_gf o, const uint8_t n[32]) {
    for (uint32_t i = 0u; i < 16u; ++i) {
        o[i] = (int64_t)n[2u * i] + ((int64_t)n[2u * i + 1u] << 8u);
    }
    o[15] &= 0x7fff;
}

/* Invert z mod (2^255 - 19): z^(p - 2) */
static ED_NOINLINE void ed_inv25519(ed_gf o, const ed_gf i) {
    ed_gf c;
    ed_gf_copy(c, i);
    for (int a = 253; a >= 0; --a) {
        ed_gf_sq(c, c);
        if (a != 2 && a != 4) ed_gf_mul(c, c, i);
    }
    ed_gf_copy(o, c);
}

/* z^((p - 5) / 8) = z^(2^252 - 3) */
static ED_NOINLINE void ed_pow2523(ed_gf o, const ed_gf i) {
    ed_gf c;
    ed_gf_copy(c, i);
    for (int a = 250; a >= 0; --a) {
        ed_gf_sq(c, c);
        if (a != 1) ed_gf_mul(c, c, i);
    }
    ed_gf_copy(o, c);
}

/* Extended twisted Edwards coordinates: p[0]=X, p[1]=Y, p[2]=Z, p[3]=T */
static ED_NOINLINE void ed_pt_add(ed_gf p[4], const ed_gf q[4]) {
    static const uint16_t k_d2[16] = {
        0xf159u, 0x26b2u, 0x9b94u, 0xebd6u, 0xb156u, 0x8283u, 0x149au, 0x00e0u,
        0xd130u, 0xeef3u, 0x80f2u, 0x198eu, 0xfce7u, 0x56dfu, 0xd9dcu, 0x2406u
    };
    ed_gf a, b, c, d, t, e, f, g, h, d2;
    ed_gf_load_u16(d2, k_d2);
    ed_gf_sub(a, p[1], p[0]);
    ed_gf_sub(t, q[1], q[0]);
    ed_gf_mul(a, a, t);
    ed_gf_add(b, p[0], p[1]);
    ed_gf_add(t, q[0], q[1]);
    ed_gf_mul(b, b, t);
    ed_gf_mul(c, p[3], q[3]);
    ed_gf_mul(c, c, d2);
    ed_gf_mul(d, p[2], q[2]);
    ed_gf_add(d, d, d);
    ed_gf_sub(e, b, a);
    ed_gf_sub(f, d, c);
    ed_gf_add(g, d, c);
    ed_gf_add(h, b, a);
    ed_gf_mul(p[0], e, f);
    ed_gf_mul(p[1], h, g);
    ed_gf_mul(p[2], g, f);
    ed_gf_mul(p[3], e, h);
}

static ED_NOINLINE void ed_pt_cswap(ed_gf p[4], ed_gf q[4], int b) {
    for (uint32_t i = 0u; i < 4u; ++i) ed_sel25519(p[i], q[i], b);
}

static ED_NOINLINE void ed_scalarmult(ed_gf p[4], const ed_gf q_in[4], const uint8_t s[32]) {
    ed_gf q[4];
    for (uint32_t i = 0u; i < 4u; ++i) ed_gf_copy(q[i], q_in[i]);
    ed_gf_zero(p[0]);
    ed_gf_one(p[1]);
    ed_gf_one(p[2]);
    ed_gf_zero(p[3]);
    for (int i = 255; i >= 0; --i) {
        int b = (int)((s[i >> 3] >> (i & 7)) & 1u);
        ed_pt_cswap(p, q, b);
        ed_pt_add(q, p);
        ed_pt_add(p, p);
        ed_pt_cswap(p, q, b);
    }
}

static ED_NOINLINE void ed_scalarbase(ed_gf p[4], const uint8_t s[32]) {
    static const uint16_t k_bx[16] = {
        0xd51au, 0x8f25u, 0x2d60u, 0xc956u, 0xa7b2u, 0x9525u, 0xc760u, 0x692cu,
        0xdc5cu, 0xfdd6u, 0xe231u, 0xc0a4u, 0x53feu, 0xcd6eu, 0x36d3u, 0x2169u
    };
    static const uint16_t k_by[16] = {
        0x6658u, 0x6666u, 0x6666u, 0x6666u, 0x6666u, 0x6666u, 0x6666u, 0x6666u,
        0x6666u, 0x6666u, 0x6666u, 0x6666u, 0x6666u, 0x6666u, 0x6666u, 0x6666u
    };
    ed_gf q[4];
    ed_gf_load_u16(q[0], k_bx);
    ed_gf_load_u16(q[1], k_by);
    ed_gf_one(q[2]);
    ed_gf_mul(q[3], q[0], q[1]);
    ed_scalarmult(p, q, s);
}

static ED_NOINLINE void ed_pack_point(uint8_t r[32], const ed_gf p[4]) {
    ed_gf tx, ty, zi;
    ed_inv25519(zi, p[2]);
    ed_gf_mul(tx, p[0], zi);
    ed_gf_mul(ty, p[1], zi);
    ed_pack25519(r, ty);
    r[31] ^= (uint8_t)(ed_par25519(tx) << 7u);
}

/* Strict RFC 8032 canonical y check: reject y >= 2^255 - 19 */
static ED_NOINLINE int ed_y_is_canonical(const uint8_t p[32]) {
    uint8_t top = (uint8_t)(p[31] & 0x7fu);
    if (top < 0x7fu) return 1;
    for (uint32_t i = 30u; i >= 1u; --i) {
        if (p[i] < 0xffu) return 1;
    }
    return (p[0] < 0xedu) ? 1 : 0;
}

/* Strict RFC 8032 canonical scalar check: reject s >= L */
static ED_NOINLINE int ed_scalar_is_canonical(const uint8_t s[32]) {
    static const uint8_t k_l[32] = {
        0xedu, 0xd3u, 0xf5u, 0x5cu, 0x1au, 0x63u, 0x12u, 0x58u,
        0xd6u, 0x9cu, 0xf7u, 0xa2u, 0xdeu, 0xf9u, 0xdeu, 0x14u,
        0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u,
        0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x10u
    };
    for (int i = 31; i >= 0; --i) {
        if (s[i] < k_l[i]) return 1;
        if (s[i] > k_l[i]) return 0;
    }
    return 0; /* s == L is NOT canonical */
}

/* Strict RFC 8032 point decode returning -P = (-x, y, 1, -x*y); returns 0 on OK, -1 on invalid */
static ED_NOINLINE int ed_unpackneg(ed_gf r[4], const uint8_t p[32]) {
    static const uint16_t k_d[16] = {
        0x78a3u, 0x1359u, 0x4dcau, 0x75ebu, 0xd8abu, 0x4141u, 0x0a4du, 0x0070u,
        0xe898u, 0x7779u, 0x4079u, 0x8cc7u, 0xfe73u, 0x2b6fu, 0x6ceeu, 0x5203u
    };
    static const uint16_t k_i[16] = {
        0xa0b0u, 0x4a0eu, 0x1b27u, 0xc4eeu, 0xe478u, 0xad2fu, 0x1806u, 0x2f43u,
        0xd7a7u, 0x3dfbu, 0x0099u, 0x2b4du, 0xdf0bu, 0x4fc1u, 0x2480u, 0x2b83u
    };
    if (!ed_y_is_canonical(p)) return -1;

    ed_gf t, chk, num, den, den2, den4, den6, gf0, gf1, d_val, i_val;
    ed_gf_zero(gf0);
    ed_gf_one(gf1);
    ed_gf_load_u16(d_val, k_d);
    ed_gf_load_u16(i_val, k_i);

    ed_gf_one(r[2]);
    ed_unpack25519(r[1], p);
    ed_gf_sq(num, r[1]);
    ed_gf_mul(den, num, d_val);
    ed_gf_sub(num, num, r[2]); /* y^2 - 1 */
    ed_gf_add(den, r[2], den); /* d*y^2 + 1 */

    ed_gf_sq(den2, den);
    ed_gf_sq(den4, den2);
    ed_gf_mul(den6, den4, den2);
    ed_gf_mul(t, den6, num);
    ed_gf_mul(t, t, den);      /* num * den^7 */
    ed_pow2523(t, t);          /* (num * den^7)^((p-5)/8) */
    ed_gf_mul(t, t, num);
    ed_gf_mul(t, t, den);
    ed_gf_mul(t, t, den);
    ed_gf_mul(r[0], t, den);   /* num * den^3 * (num * den^7)^((p-5)/8) */

    ed_gf_sq(chk, r[0]);
    ed_gf_mul(chk, chk, den);
    if (ed_neq25519(chk, num)) ed_gf_mul(r[0], r[0], i_val);

    ed_gf_sq(chk, r[0]);
    ed_gf_mul(chk, chk, den);
    if (ed_neq25519(chk, num)) return -1;

    uint8_t x_packed[32];
    ed_pack25519(x_packed, r[0]);
    uint8_t x_nonzero = 0u;
    for (uint32_t j = 0u; j < 32u; ++j) x_nonzero |= x_packed[j];
    uint8_t sign_bit = (uint8_t)((p[31] >> 7u) & 1u);
    if (x_nonzero == 0u && sign_bit == 1u) return -1; /* RFC 8032 Sec 5.1.3 */

    if ((x_packed[0] & 1u) == sign_bit) {
        ed_gf_sub(r[0], gf0, r[0]);
    }
    ed_gf_mul(r[3], r[0], r[1]);
    return 0;
}

/* Reduce 64-byte signed array x[0..63] modulo group order L into r[0..31] */
static ED_NOINLINE void ed_modL(uint8_t r[32], int64_t x[64]) {
    static const uint8_t k_l[32] = {
        0xedu, 0xd3u, 0xf5u, 0x5cu, 0x1au, 0x63u, 0x12u, 0x58u,
        0xd6u, 0x9cu, 0xf7u, 0xa2u, 0xdeu, 0xf9u, 0xdeu, 0x14u,
        0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u,
        0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x00u, 0x10u
    };
    for (int i = 63; i >= 32; --i) {
        int64_t carry = 0;
        int j = i - 32;
        for (; j < i - 12; ++j) {
            x[j] += carry - 16 * x[i] * (int64_t)k_l[j - (i - 32)];
            carry = ed_asr8(x[j] + 128);
            x[j] -= (int64_t)((uint64_t)carry << 8u);
        }
        x[j] += carry;
        x[i] = 0;
    }
    int64_t carry = 0;
    int64_t q31 = ed_asr4(x[31]);
    for (int j = 0; j < 32; ++j) {
        x[j] += carry - (q31 * (int64_t)k_l[j]);
        carry = ed_asr8(x[j]);
        x[j] &= 255;
    }
    for (int j = 0; j < 32; ++j) x[j] -= carry * (int64_t)k_l[j];
    for (int i = 0; i < 32; ++i) {
        x[i + 1] += ed_asr8(x[i]);
        r[i] = (uint8_t)(x[i] & 255);
    }
}

static ED_NOINLINE void ed_reduce(uint8_t r[64]) {
    int64_t x[64];
    for (uint32_t i = 0u; i < 64u; ++i) x[i] = (int64_t)r[i];
    for (uint32_t i = 0u; i < 64u; ++i) r[i] = 0u;
    ed_modL(r, x);
    ed_wipe(x, sizeof(x));
}

/* =========================================================================
 * Public RFC 8032 Ed25519 API (seed -> pubkey, sign, verify)
 * ========================================================================= */
static ED_NOINLINE void ed25519_publickey(const uint8_t seed[32], uint8_t pk[32]) {
    uint8_t h[64];
    ed_gf p[4];
    ed_sha512(seed, 32u, h);
    h[0]  &= 248u;
    h[31] &= 127u;
    h[31] |= 64u;
    ed_scalarbase(p, h);
    ed_pack_point(pk, p);
    ed_wipe(h, sizeof(h));
}

static ED_NOINLINE void ed25519_sign_with_pk(const uint8_t seed[32],
                                             const uint8_t pk[32],
                                             const uint8_t *msg,
                                             size_t mlen,
                                             uint8_t sig[64]) {
    uint8_t az[64], r_hash[64], hram[64];
    int64_t x[64];
    ed_gf p[4];
    ed_sha512_ctx st;

    /* 1. Expand 32-byte seed: az[0..31] clamped scalar a, az[32..63] prefix */
    ed_sha512(seed, 32u, az);
    az[0]  &= 248u;
    az[31] &= 127u;
    az[31] |= 64u;

    /* 2. Deterministic nonce r = SHA-512(az[32..63] || msg) mod L */
    ed_sha512_init(&st);
    ed_sha512_update(&st, az + 32u, 32u);
    ed_sha512_update(&st, msg, mlen);
    ed_sha512_final(&st, r_hash);
    ed_reduce(r_hash);

    /* 3. R = [r]B -> sig[0..31] */
    ed_scalarbase(p, r_hash);
    ed_pack_point(sig, p);

    /* 4. k = SHA-512(R || pk || msg) mod L */
    ed_sha512_init(&st);
    ed_sha512_update(&st, sig, 32u);
    ed_sha512_update(&st, pk, 32u);
    ed_sha512_update(&st, msg, mlen);
    ed_sha512_final(&st, hram);
    ed_reduce(hram);

    /* 5. S = (r + k * a) mod L -> sig[32..63] */
    for (uint32_t i = 0u; i < 64u; ++i) x[i] = 0;
    for (uint32_t i = 0u; i < 32u; ++i) x[i] = (int64_t)r_hash[i];
    for (uint32_t i = 0u; i < 32u; ++i) {
        for (uint32_t j = 0u; j < 32u; ++j) {
            x[i + j] += (int64_t)hram[i] * (int64_t)az[j];
        }
    }
    ed_modL(sig + 32u, x);

    ed_wipe(az, sizeof(az));
    ed_wipe(r_hash, sizeof(r_hash));
    ed_wipe(hram, sizeof(hram));
    ed_wipe(x, sizeof(x));
}

static inline void ed25519_sign(const uint8_t seed[32],
                                     const uint8_t *msg,
                                     size_t mlen,
                                     uint8_t sig[64]) {
    uint8_t pk[32];
    ed25519_publickey(seed, pk);
    ed25519_sign_with_pk(seed, pk, msg, mlen, sig);
}

/* Returns 1 if RFC 8032 Ed25519 signature is strictly valid, 0 otherwise */
static ED_NOINLINE int ed25519_verify(const uint8_t pk[32],
                                      const uint8_t *msg,
                                      size_t mlen,
                                      const uint8_t sig[64]) {
    if (!pk || !sig) return 0;
    if (!ed_scalar_is_canonical(sig + 32u)) return 0;

    ed_gf q_negA[4], q_negR[4], p[4], t[4];
    if (ed_unpackneg(q_negA, pk) != 0) return 0;
    if (ed_unpackneg(q_negR, sig) != 0) return 0;

    uint8_t hram[64], check_r[32];
    ed_sha512_ctx st;
    ed_sha512_init(&st);
    ed_sha512_update(&st, sig, 32u);
    ed_sha512_update(&st, pk, 32u);
    ed_sha512_update(&st, msg, mlen);
    ed_sha512_final(&st, hram);
    ed_reduce(hram);

    /* Compute [S]B + [k](-A) = [S]B - [k]A and check == R */
    ed_scalarmult(p, q_negA, hram);
    ed_scalarbase(t, sig + 32u);
    ed_pt_add(p, t);
    ed_pack_point(check_r, p);
    return ed_ct_eq(check_r, sig, 32u);
}

#ifdef __cplusplus
}
#endif

#endif /* A7CII_ED25519_FREESTANDING_H */
