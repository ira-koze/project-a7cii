/*
 * SPDX-FileCopyrightText: 2026 project-a7cii-pilot-ap contributors
 * SPDX-License-Identifier: GPL-3.0-only
 *
 * Compact freestanding-safe FIPS 180-4 SHA-256 implementation.
 * Zero external library dependencies, zero libc calls (safe under
 * -fno-builtin / -target aarch64-freestanding-none), zero ARMv8.1 LSE.
 */
#ifndef PILOT_SHA256_H
#define PILOT_SHA256_H

typedef struct {
    unsigned int state[8];
    unsigned long long total_bytes;
    unsigned char buf[64];
    unsigned int buf_len;
} pilot_sha256_ctx;

static inline unsigned int pilot_sha256_rotr32(unsigned int x, unsigned int n)
{
    return (x >> n) | (x << (32u - n));
}

static void pilot_sha256_compress(unsigned int state[8], const unsigned char block[64])
{
    static const unsigned int k[64] = {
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
    unsigned int w[64];
    for (unsigned int i = 0; i < 16u; ++i) {
        w[i] = ((unsigned int)block[i * 4u + 0u] << 24) |
               ((unsigned int)block[i * 4u + 1u] << 16) |
               ((unsigned int)block[i * 4u + 2u] <<  8) |
               ((unsigned int)block[i * 4u + 3u]);
    }
    for (unsigned int i = 16u; i < 64u; ++i) {
        unsigned int s0 = pilot_sha256_rotr32(w[i - 15u], 7u) ^
                          pilot_sha256_rotr32(w[i - 15u], 18u) ^
                          (w[i - 15u] >> 3);
        unsigned int s1 = pilot_sha256_rotr32(w[i - 2u], 17u) ^
                          pilot_sha256_rotr32(w[i - 2u], 19u) ^
                          (w[i - 2u] >> 10);
        w[i] = w[i - 16u] + s0 + w[i - 7u] + s1;
    }

    unsigned int a = state[0], b = state[1], c = state[2], d = state[3];
    unsigned int e = state[4], f = state[5], g = state[6], h = state[7];
    for (unsigned int i = 0; i < 64u; ++i) {
        unsigned int S1 = pilot_sha256_rotr32(e, 6u) ^
                          pilot_sha256_rotr32(e, 11u) ^
                          pilot_sha256_rotr32(e, 25u);
        unsigned int ch = (e & f) ^ ((~e) & g);
        unsigned int temp1 = h + S1 + ch + k[i] + w[i];
        unsigned int S0 = pilot_sha256_rotr32(a, 2u) ^
                          pilot_sha256_rotr32(a, 13u) ^
                          pilot_sha256_rotr32(a, 22u);
        unsigned int maj = (a & b) ^ (a & c) ^ (b & c);
        unsigned int temp2 = S0 + maj;
        h = g; g = f; f = e; e = d + temp1;
        d = c; c = b; b = a; a = temp1 + temp2;
    }
    state[0] += a; state[1] += b; state[2] += c; state[3] += d;
    state[4] += e; state[5] += f; state[6] += g; state[7] += h;
}

static inline void pilot_sha256_init(pilot_sha256_ctx *ctx)
{
    ctx->state[0] = 0x6a09e667u;
    ctx->state[1] = 0xbb67ae85u;
    ctx->state[2] = 0x3c6ef372u;
    ctx->state[3] = 0xa54ff53au;
    ctx->state[4] = 0x510e527fu;
    ctx->state[5] = 0x9b05688cu;
    ctx->state[6] = 0x1f83d9abu;
    ctx->state[7] = 0x5be0cd19u;
    ctx->total_bytes = 0ULL;
    ctx->buf_len = 0u;
}

static inline void pilot_sha256_update(pilot_sha256_ctx *ctx,
                                       const void *data,
                                       unsigned long len)
{
    const unsigned char *p = (const unsigned char *)data;
    ctx->total_bytes += (unsigned long long)len;
    if (ctx->buf_len > 0u) {
        unsigned int need = 64u - ctx->buf_len;
        if (len < (unsigned long)need) {
            for (unsigned long i = 0; i < len; ++i)
                ctx->buf[ctx->buf_len++] = p[i];
            return;
        }
        for (unsigned int i = 0; i < need; ++i)
            ctx->buf[ctx->buf_len++] = p[i];
        pilot_sha256_compress(ctx->state, ctx->buf);
        p += need;
        len -= need;
        ctx->buf_len = 0u;
    }
    while (len >= 64UL) {
        pilot_sha256_compress(ctx->state, p);
        p += 64UL;
        len -= 64UL;
    }
    for (unsigned long i = 0; i < len; ++i)
        ctx->buf[ctx->buf_len++] = p[i];
}

static inline void pilot_sha256_final(pilot_sha256_ctx *ctx, unsigned char out[32])
{
    unsigned char tail[128];
    for (unsigned int i = 0; i < 128u; ++i) tail[i] = 0u;
    for (unsigned int i = 0; i < ctx->buf_len; ++i) tail[i] = ctx->buf[i];
    tail[ctx->buf_len] = 0x80u;
    unsigned int pad_len = (ctx->buf_len < 56u) ? 64u : 128u;
    unsigned long long bits = ctx->total_bytes * 8ULL;
    for (unsigned int i = 0; i < 8u; ++i) {
        tail[pad_len - 1u - i] = (unsigned char)(bits >> (i * 8u));
    }
    pilot_sha256_compress(ctx->state, tail);
    if (pad_len == 128u)
        pilot_sha256_compress(ctx->state, tail + 64u);
    for (unsigned int i = 0; i < 8u; ++i) {
        out[i * 4u + 0u] = (unsigned char)(ctx->state[i] >> 24);
        out[i * 4u + 1u] = (unsigned char)(ctx->state[i] >> 16);
        out[i * 4u + 2u] = (unsigned char)(ctx->state[i] >>  8);
        out[i * 4u + 3u] = (unsigned char)(ctx->state[i]);
    }
}

static inline int pilot_sha256_parse_hex(const char *hex, unsigned char out[32])
{
    if (!hex) return 0;
    for (unsigned int i = 0; i < 64u; ++i) {
        if (hex[i] == '\0') return 0;
    }
    if (hex[64] != '\0') return 0;
    for (unsigned int i = 0; i < 32u; ++i) {
        int hi = -1, lo = -1;
        unsigned char c0 = (unsigned char)hex[i * 2u];
        unsigned char c1 = (unsigned char)hex[i * 2u + 1u];
        if (c0 >= '0' && c0 <= '9') hi = (int)(c0 - '0');
        else if (c0 >= 'a' && c0 <= 'f') hi = 10 + (int)(c0 - 'a');
        else if (c0 >= 'A' && c0 <= 'F') hi = 10 + (int)(c0 - 'A');
        if (c1 >= '0' && c1 <= '9') lo = (int)(c1 - '0');
        else if (c1 >= 'a' && c1 <= 'f') lo = 10 + (int)(c1 - 'a');
        else if (c1 >= 'A' && c1 <= 'F') lo = 10 + (int)(c1 - 'A');
        if (hi < 0 || lo < 0) return 0;
        out[i] = (unsigned char)((hi << 4) | lo);
    }
    return 1;
}

static inline void pilot_sha256_to_hex(const unsigned char digest[32], char out[65])
{
    static const char hx[] = "0123456789abcdef";
    for (unsigned int i = 0; i < 32u; ++i) {
        out[i * 2u]      = hx[(digest[i] >> 4) & 0xfu];
        out[i * 2u + 1u] = hx[digest[i] & 0xfu];
    }
    out[64] = '\0';
}

#endif /* PILOT_SHA256_H */
