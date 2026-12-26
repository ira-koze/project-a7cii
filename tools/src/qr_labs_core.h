/*
 * qr_labs_core.h -- Wave 39 Deliverable 2: GoPro Labs-Style Optical QR Config,
 *                   Sub-Frame Timecode Sync & On-Screen Crew QR Renderer (`qr_labs_c2_v1`)
 *
 * Pure freestanding integer C11 ISO/IEC 18004 QR Version 1-3 Codec:
 *   - 0 libc, 0 heap, 0 FP/SIMD, 0 ADRP, 0 ARMv8.1 LSE, 0 NAND, 0 NVRAM.
 *   - GF(256) (poly 0x11D) Reed-Solomon Encoder & Full Berlekamp-Massey + Chien + Forney Decoder
 *   - BCH(15,5) Format Info Encoder & Nearest-Hamming Error-Correcting Decoder
 *   - Pure-Integer Adaptive Threshold + 1:1:3:1:1 Finder Detector + Perspective/Affine Grid Sampler
 *   - GoPro Labs-Style Cinema Command Parser (`!T<ms>`, `!S<R>/<S>/<T>`, `!C<tag>`)
 *   - High-Contrast RGBA4444 (fmt=1) & ABGR8888 (fmt=2) 640x480 OSD QR Card Renderer + 5x7 Font
 *
 * SPDX-License-Identifier: GPL-3.0-only
 */
#ifndef WAVE39_QR_LABS_CORE_H
#define WAVE39_QR_LABS_CORE_H

typedef unsigned char      qr_u8;
typedef unsigned short     qr_u16;
typedef short              qr_i16;
typedef unsigned int       qr_u32;
typedef int                qr_i32;
#ifndef HOST_TEST
typedef unsigned long      qr_u64;
typedef long               qr_i64;
#else
typedef unsigned long long qr_u64;
typedef long long          qr_i64;
#endif

#define QRLB_MAGIC              0x424C5251u /* 'QRLB' */
#define QRLB_VERSION            1u
#define QRLB_NROWS              6u
#define QRLB_PEER_DATA_OFF      0x0200u
#define UX_SRC_QRLABS           50u

/* Menu rows (exclusive dead-parent leaf 0x026A @ 0x05AE0B18 + orphan rows 5207..5212) */
#define QRLB_MODE_OFF           0u /* Row 0: Off (stops scanner & clears on-screen QR) */
#define QRLB_MODE_SCAN          1u /* Row 1: Scan QR: Sync TC & Config                 */
#define QRLB_MODE_SHOW_WIFI     2u /* Row 2: Show QR: Wi-Fi Gallery                    */
#define QRLB_MODE_SHOW_SLATE    3u /* Row 3: Show QR: Active Slate + TC                */
#define QRLB_MODE_SHOW_RIG      4u /* Row 4: Show QR: Camera Rig Card                  */
#define QRLB_MODE_SELFTEST      5u /* Row 5: QR Self-Test (Loopback)                   */

/* Error codes */
#define QRLB_ERR_NONE           0u
#define QRLB_ERR_NO_DLSYM       1u
#define QRLB_ERR_PTHREAD        2u
#define QRLB_ERR_MMAP           3u
#define QRLB_ERR_DMA            4u
#define QRLB_ERR_OSD            5u
#define QRLB_ERR_SELFTEST       6u

/* QR Version 1-3 bounds */
#define QRLB_MAX_VER            3u
#define QRLB_MAX_DIM            29u
#define QRLB_MAX_CODEWORDS      70u
#define QRLB_MAX_ECC            36u
#define QRLB_MAX_PAYLOAD        53u  /* V3-L byte-mode capacity */

/* Optical scanner frame dimensions (matches Ver. 2.01 LC PRC L1 320x180 luma) */
#define QRLB_LUMA_W             320u
#define QRLB_LUMA_H             180u
#define QRLB_LUMA_BYTES         (QRLB_LUMA_W * QRLB_LUMA_H)

/* Error correction levels (ISO 2-bit indicators) */
#define QRLB_ECL_L              0u /* format bits 01 */
#define QRLB_ECL_M              1u /* format bits 00 */
#define QRLB_ECL_Q              2u /* format bits 11 */
#define QRLB_ECL_H              3u /* format bits 10 */

/* Command bitmask returned by qrlb_parse_command() */
#define QRLB_CMD_HAS_TC         (1u << 0)
#define QRLB_CMD_HAS_SLATE      (1u << 1)
#define QRLB_CMD_HAS_PRESET     (1u << 2)

/* Lock-free peer telemetry exposed at H.data + 0x0200 */
struct qrlb_peer_telem {
    qr_u32 magic;         /* +0x00: 'QRLB' */
    qr_u32 version;       /* +0x04: 1 */
    qr_u32 mode;          /* +0x08: 0..5 */
    qr_u32 qr_visible;    /* +0x0c: 1 while QR card active on OSD */
    qr_u32 scans_ok;      /* +0x10 */
    qr_u32 rs_corrections;/* +0x14 */
    qr_i32 tc_offset_ms;  /* +0x18: last synced sub-frame TC delta (ms) */
    qr_u32 roll;          /* +0x1c */
    qr_u32 scene;         /* +0x20 */
    qr_u32 take;          /* +0x24 */
    qr_u32 loopback_ok;   /* +0x28 */
    qr_u32 seq;           /* +0x2c */
    char   preset[16];    /* +0x30..+0x3f */
};
_Static_assert(sizeof(struct qrlb_peer_telem) == 64u, "qrlb_peer_telem must be 64 B");

struct qrlb_matrix {
    qr_u8 ver;                                 /* 1..3 */
    qr_u8 dim;                                 /* 21, 25, or 29 */
    qr_u8 ecl;                                 /* QRLB_ECL_* */
    qr_u8 mask;                                /* 0..7 */
    qr_u8 mod[QRLB_MAX_DIM * QRLB_MAX_DIM];    /* 1 = black (dark), 0 = white (light) */
};

struct qrlb_parsed_cmd {
    qr_u32 flags;          /* QRLB_CMD_HAS_* */
    qr_u64 epoch_ms;       /* from !T<unix_ms> */
    qr_u32 roll;           /* 1..99 */
    qr_u32 scene;          /* 1..999 */
    qr_u32 take;           /* 1..999 */
    char   preset[16];     /* from !C<name> */
};

struct qrlb_decode_result {
    qr_u32 ok;
    qr_u32 ver;
    qr_u32 ecl;
    qr_u32 mask;
    qr_u32 rs_errors_fixed;
    qr_u32 payload_len;
    char   payload[QRLB_MAX_PAYLOAD + 1u];
};

/* =========================================================================
 * Freestanding Integer & String Helpers
 * ========================================================================= */
static inline void qrlb_zero(void *p, qr_u32 n) {
    qr_u8 *b = (qr_u8 *)p;
    for (qr_u32 i = 0u; i < n; i++) b[i] = 0u;
}

static inline void qrlb_copy(void *dst, const void *src, qr_u32 n) {
    qr_u8 *d = (qr_u8 *)dst;
    const qr_u8 *s = (const qr_u8 *)src;
    for (qr_u32 i = 0u; i < n; i++) d[i] = s[i];
}

static inline qr_u32 qrlb_strlen(const char *s) {
    if (!s) return 0u;
    qr_u32 n = 0u;
    while (s[n] != '\0') n++;
    return n;
}

static inline qr_u32 qrlb_app_ch(char *dst, qr_u32 pos, qr_u32 cap, char c) {
    if (cap == 0u) return 0u;
    if (pos + 1u < cap) { dst[pos++] = c; dst[pos] = '\0'; }
    else dst[cap - 1u] = '\0';
    return pos;
}

static inline qr_u32 qrlb_app_str(char *dst, qr_u32 pos, qr_u32 cap, const char *s) {
    if (!s || cap == 0u) return pos;
    while (*s != '\0' && pos + 1u < cap) dst[pos++] = *s++;
    dst[(pos < cap) ? pos : (cap - 1u)] = '\0';
    return pos;
}

static inline qr_u32 qrlb_app_u32(char *dst, qr_u32 pos, qr_u32 cap, qr_u32 v) {
    char tmp[12];
    qr_u32 n = 0u;
    do { tmp[n++] = (char)('0' + (v % 10u)); v /= 10u; } while (v != 0u && n < 12u);
    while (n > 0u) pos = qrlb_app_ch(dst, pos, cap, tmp[--n]);
    return pos;
}

static inline qr_u32 qrlb_app_u2(char *dst, qr_u32 pos, qr_u32 cap, qr_u32 v) {
    v %= 100u;
    pos = qrlb_app_ch(dst, pos, cap, (char)('0' + (v / 10u)));
    pos = qrlb_app_ch(dst, pos, cap, (char)('0' + (v % 10u)));
    return pos;
}

static inline qr_u32 qrlb_isqrt(qr_u64 x) {
    qr_u64 res = 0ULL;
    qr_u64 bit = 1ULL << 62u;
    while (bit > x) bit >>= 2u;
    while (bit != 0ULL) {
        if (x >= res + bit) {
            x -= res + bit;
            res = (res >> 1u) + bit;
        } else {
            res >>= 1u;
        }
        bit >>= 2u;
    }
    return (qr_u32)res;
}

/* =========================================================================
 * GF(256) Arithmetic (Primitive Polynomial x^8 + x^4 + x^3 + x^2 + 1 = 0x11D)
 * ========================================================================= */
static inline qr_u8 qr_gf_mul(qr_u8 a, qr_u8 b) {
    qr_u8 r = 0u;
    for (qr_u32 i = 0u; i < 8u; i++) {
        if (b & 1u) r ^= a;
        qr_u8 hi = (qr_u8)(a & 0x80u);
        a = (qr_u8)(a << 1u);
        if (hi) a ^= 0x1Du;
        b >>= 1u;
    }
    return r;
}

static inline qr_u8 qr_gf_pow(qr_u8 base, qr_u32 exp) {
    qr_u8 r = 1u;
    qr_u8 a = base;
    while (exp > 0u) {
        if (exp & 1u) r = qr_gf_mul(r, a);
        a = qr_gf_mul(a, a);
        exp >>= 1u;
    }
    return r;
}

static inline qr_u8 qr_gf_inv(qr_u8 a) {
    if (a == 0u) return 0u;
    return qr_gf_pow(a, 254u);
}

static inline qr_u8 qr_gf_div(qr_u8 a, qr_u8 b) {
    if (a == 0u || b == 0u) return 0u;
    return qr_gf_mul(a, qr_gf_inv(b));
}

/* Compute QR Reed-Solomon ECC bytes: gen(x) = prod_{i=0..ec_len-1} (x - alpha^i) */
static inline void qr_rs_encode(const qr_u8 *data, qr_u32 data_len,
                                qr_u8 *ecc_out, qr_u32 ec_len) {
    qr_u8 gen[QRLB_MAX_ECC + 1u];
    qrlb_zero(gen, (qr_u32)sizeof(gen));
    gen[0] = 1u;
    qr_u8 root = 1u;
    for (qr_u32 i = 0u; i < ec_len; i++) {
        for (qr_u32 j = i + 1u; j > 0u; j--) {
            gen[j] = (qr_u8)(gen[j - 1u] ^ qr_gf_mul(gen[j], root));
        }
        gen[0] = qr_gf_mul(gen[0], root);
        root = qr_gf_mul(root, 2u);
    }
    /* Note: gen[ec_len] == 1 (leading coeff), gen[0] == constant term */
    qrlb_zero(ecc_out, ec_len);
    for (qr_u32 i = 0u; i < data_len; i++) {
        qr_u8 factor = (qr_u8)(data[i] ^ ecc_out[0]);
        for (qr_u32 j = 0u; j + 1u < ec_len; j++) {
            ecc_out[j] = (qr_u8)(ecc_out[j + 1u] ^ qr_gf_mul(gen[ec_len - 1u - j], factor));
        }
        ecc_out[ec_len - 1u] = qr_gf_mul(gen[0], factor);
    }
}

/*
 * Full GF(256) Reed-Solomon Error Corrector (Syndrome + Berlekamp-Massey + Chien + Forney).
 * Codeword `cw[0..total_len-1]` has `cw[0]` as highest-degree coeff x^(total_len-1).
 * Returns >= 0 (number of corrected symbol errors), or -1 if uncorrectable!
 */
static inline qr_i32 qr_rs_decode(qr_u8 *cw, qr_u32 total_len, qr_u32 ec_len) {
    if (!cw || ec_len == 0u || ec_len > QRLB_MAX_ECC || total_len <= ec_len || total_len > QRLB_MAX_CODEWORDS) {
        return -1;
    }

    /* 1. Compute syndromes S[j] = r(alpha^j), j = 0..ec_len-1 */
    qr_u8 S[QRLB_MAX_ECC];
    qr_u32 any_nz = 0u;
    qr_u8 aj = 1u;
    for (qr_u32 j = 0u; j < ec_len; j++) {
        qr_u8 val = 0u;
        for (qr_u32 i = 0u; i < total_len; i++) {
            val = (qr_u8)(qr_gf_mul(val, aj) ^ cw[i]);
        }
        S[j] = val;
        any_nz |= val;
        aj = qr_gf_mul(aj, 2u);
    }
    if (any_nz == 0u) return 0;

    /* 2. Berlekamp-Massey algorithm -> error locator polynomial C(x) = 1 + C[1]x + ... + C[L]x^L */
    qr_u8 C[QRLB_MAX_ECC + 1u];
    qr_u8 B[QRLB_MAX_ECC + 1u];
    qr_u8 T[QRLB_MAX_ECC + 1u];
    qrlb_zero(C, (qr_u32)sizeof(C));
    qrlb_zero(B, (qr_u32)sizeof(B));
    C[0] = 1u;
    B[0] = 1u;
    qr_u32 L = 0u;
    qr_u32 m = 1u;
    qr_u8  b = 1u;

    for (qr_u32 n = 0u; n < ec_len; n++) {
        qr_u8 d = S[n];
        for (qr_u32 i = 1u; i <= L; i++) {
            d ^= qr_gf_mul(C[i], S[n - i]);
        }
        if (d == 0u) {
            m++;
        } else {
            qrlb_copy(T, C, ec_len + 1u);
            qr_u8 coef = qr_gf_div(d, b);
            for (qr_u32 i = 0u; i + m <= ec_len; i++) {
                C[i + m] ^= qr_gf_mul(coef, B[i]);
            }
            if (2u * L <= n) {
                L = n + 1u - L;
                qrlb_copy(B, T, ec_len + 1u);
                b = d;
                m = 1u;
            } else {
                m++;
            }
        }
    }

    if (L == 0u || L * 2u > ec_len) return -1;

    /* 3. Chien search: find all positions pos in [0..total_len-1] where C(X_k^-1) == 0,
     *    with X_k = alpha^(total_len - 1 - pos). */
    qr_u32 err_pos[QRLB_MAX_ECC];
    qr_u8  err_xinv[QRLB_MAX_ECC];
    qr_u8  err_x[QRLB_MAX_ECC];
    qr_u32 found = 0u;

    for (qr_u32 pos = 0u; pos < total_len; pos++) {
        qr_u32 power = total_len - 1u - pos;
        qr_u8 x    = qr_gf_pow(2u, power);
        qr_u8 xinv = qr_gf_inv(x);
        qr_u8 eval = 0u;
        qr_u8 xp   = 1u;
        for (qr_u32 i = 0u; i <= L; i++) {
            eval ^= qr_gf_mul(C[i], xp);
            xp = qr_gf_mul(xp, xinv);
        }
        if (eval == 0u) {
            if (found >= L) return -1;
            err_pos[found]  = pos;
            err_x[found]    = x;
            err_xinv[found] = xinv;
            found++;
        }
    }
    if (found != L) return -1;

    /* 4. Error evaluator Omega(x) = S(x) * C(x) mod x^ec_len */
    qr_u8 Omega[QRLB_MAX_ECC];
    qrlb_zero(Omega, ec_len);
    for (qr_u32 i = 0u; i < ec_len; i++) {
        qr_u8 sum = 0u;
        for (qr_u32 j = 0u; j <= L && j <= i; j++) {
            sum ^= qr_gf_mul(C[j], S[i - j]);
        }
        Omega[i] = sum;
    }

    /* 5. Forney formula (fcr = 0, GF(256) char 2):
     *    C'(x) = sum_{odd i} C[i] * x^(i-1)
     *    e_k   = X_k * Omega(X_k^-1) / C'(X_k^-1) */
    for (qr_u32 k = 0u; k < L; k++) {
        qr_u8 xinv = err_xinv[k];
        qr_u8 num = 0u;
        qr_u8 xp  = 1u;
        for (qr_u32 i = 0u; i < ec_len; i++) {
            num ^= qr_gf_mul(Omega[i], xp);
            xp = qr_gf_mul(xp, xinv);
        }
        qr_u8 den = 0u;
        xp = 1u;
        for (qr_u32 i = 1u; i <= L; i += 2u) {
            den ^= qr_gf_mul(C[i], xp);
            xp = qr_gf_mul(xp, qr_gf_mul(xinv, xinv));
        }
        if (den == 0u) return -1;
        qr_u8 mag = qr_gf_mul(err_x[k], qr_gf_div(num, den));
        cw[err_pos[k]] ^= mag;
    }

    /* 6. Fail-closed verification: all syndromes must now be strictly 0! */
    aj = 1u;
    for (qr_u32 j = 0u; j < ec_len; j++) {
        qr_u8 val = 0u;
        for (qr_u32 i = 0u; i < total_len; i++) {
            val = (qr_u8)(qr_gf_mul(val, aj) ^ cw[i]);
        }
        if (val != 0u) return -1;
        aj = qr_gf_mul(aj, 2u);
    }
    return (qr_i32)L;
}

/* =========================================================================
 * ISO/IEC 18004 Format BCH(15,5) & Version 1-3 Geometry Tables
 * ========================================================================= */
static inline qr_u32 qr_ecl_to_fmt_bits(qr_u32 ecl) {
    if (ecl == QRLB_ECL_L) return 1u; /* 01 */
    if (ecl == QRLB_ECL_M) return 0u; /* 00 */
    if (ecl == QRLB_ECL_Q) return 3u; /* 11 */
    return 2u;                        /* 10 = H */
}

static inline qr_u32 qr_fmt_bits_to_ecl(qr_u32 fb) {
    if (fb == 1u) return QRLB_ECL_L;
    if (fb == 0u) return QRLB_ECL_M;
    if (fb == 3u) return QRLB_ECL_Q;
    return QRLB_ECL_H;
}

static inline qr_u32 qr_format_encode(qr_u32 ecl, qr_u32 mask) {
    qr_u32 data5 = ((qr_ecl_to_fmt_bits(ecl) & 3u) << 3u) | (mask & 7u);
    qr_u32 rem = data5 << 10u;
    for (qr_i32 i = 14; i >= 10; i--) {
        if ((rem >> (qr_u32)i) & 1u) {
            rem ^= (0x537u << (qr_u32)(i - 10));
        }
    }
    return ((data5 << 10u) | rem) ^ 0x5412u;
}

static inline qr_u32 qr_popcount15(qr_u32 x) {
    qr_u32 c = 0u;
    for (qr_u32 i = 0u; i < 15u; i++) c += (x >> i) & 1u;
    return c;
}

/* Decode 15-bit format word with BCH nearest-Hamming-distance correction (<= 3 bit errors) */
static inline int qr_format_decode(qr_u32 raw15, qr_u32 *out_ecl, qr_u32 *out_mask) {
    qr_u32 best_d = 99u;
    qr_u32 best_v = 0u;
    for (qr_u32 data5 = 0u; data5 < 32u; data5++) {
        qr_u32 rem = data5 << 10u;
        for (qr_i32 i = 14; i >= 10; i--) {
            if ((rem >> (qr_u32)i) & 1u) rem ^= (0x537u << (qr_u32)(i - 10));
        }
        qr_u32 code = ((data5 << 10u) | rem) ^ 0x5412u;
        qr_u32 d = qr_popcount15((raw15 ^ code) & 0x7FFFu);
        if (d < best_d) {
            best_d = d;
            best_v = data5;
        }
    }
    if (best_d > 3u) return 0;
    if (out_ecl)  *out_ecl  = qr_fmt_bits_to_ecl((best_v >> 3u) & 3u);
    if (out_mask) *out_mask = best_v & 7u;
    return 1;
}

/* Version 1-3 block parameters: (total_cw, data_cw, ecc_per_blk, nblocks) */
struct qr_ver_ecl_spec {
    qr_u8 total_cw;
    qr_u8 data_cw;
    qr_u8 ecc_per_blk;
    qr_u8 nblocks;
};

static inline struct qr_ver_ecl_spec qr_get_spec(qr_u32 ver, qr_u32 ecl) {
    /* Exact ISO/IEC 18004 Table 9 for V1, V2, V3 across L/M/Q/H */
    static const struct qr_ver_ecl_spec k_tbl[3][4] = {
        /* V1 (21x21, 26 cw) */
        { {26u, 19u,  7u, 1u}, {26u, 16u, 10u, 1u}, {26u, 13u, 13u, 1u}, {26u,  9u, 17u, 1u} },
        /* V2 (25x25, 44 cw) */
        { {44u, 34u, 10u, 1u}, {44u, 28u, 16u, 1u}, {44u, 22u, 22u, 1u}, {44u, 16u, 28u, 1u} },
        /* V3 (29x29, 70 cw) */
        { {70u, 55u, 15u, 1u}, {70u, 44u, 26u, 1u}, {70u, 34u, 18u, 2u}, {70u, 26u, 22u, 2u} },
    };
    if (ver < 1u || ver > 3u || ecl > 3u) {
        struct qr_ver_ecl_spec z = {0u, 0u, 0u, 0u};
        return z;
    }
    return k_tbl[ver - 1u][ecl];
}

static inline int qr_mask_bit(qr_u32 mask, qr_u32 r, qr_u32 c) {
    switch (mask & 7u) {
        case 0u: return ((r + c) % 2u) == 0u;
        case 1u: return (r % 2u) == 0u;
        case 2u: return (c % 3u) == 0u;
        case 3u: return ((r + c) % 3u) == 0u;
        case 4u: return (((r / 2u) + (c / 3u)) % 2u) == 0u;
        case 5u: return (((r * c) % 2u) + ((r * c) % 3u)) == 0u;
        case 6u: return ((((r * c) % 2u) + ((r * c) % 3u)) % 2u) == 0u;
        default: return ((((r + c) % 2u) + ((r * c) % 3u)) % 2u) == 0u;
    }
}

static inline int qr_is_function_mod(qr_u32 ver, qr_u32 dim, qr_u32 r, qr_u32 c) {
    /* Top-left finder + separator + format */
    if (r <= 8u && c <= 8u) return 1;
    /* Top-right finder + separator + format */
    if (r <= 8u && c >= dim - 8u) return 1;
    /* Bottom-left finder + separator + format + dark module */
    if (r >= dim - 8u && c <= 8u) return 1;
    /* Timing patterns */
    if (r == 6u || c == 6u) return 1;
    /* Alignment pattern for V2 (18,18) and V3 (22,22) */
    if (ver == 2u || ver == 3u) {
        qr_u32 ac = (ver == 2u) ? 18u : 22u;
        if (r + 2u >= ac && r <= ac + 2u && c + 2u >= ac && c <= ac + 2u) return 1;
    }
    return 0;
}

static inline void qr_draw_finder(qr_u8 *mod, qr_u32 dim, qr_u32 r0, qr_u32 c0) {
    for (qr_i32 dr = -1; dr <= 7; dr++) {
        for (qr_i32 dc = -1; dc <= 7; dc++) {
            qr_i32 r = (qr_i32)r0 + dr;
            qr_i32 c = (qr_i32)c0 + dc;
            if (r < 0 || c < 0 || r >= (qr_i32)dim || c >= (qr_i32)dim) continue;
            int dark = 0;
            if (dr >= 0 && dr <= 6 && dc >= 0 && dc <= 6) {
                if (dr == 0 || dr == 6 || dc == 0 || dc == 6 ||
                    (dr >= 2 && dr <= 4 && dc >= 2 && dc <= 4)) {
                    dark = 1;
                }
            }
            mod[(qr_u32)r * dim + (qr_u32)c] = (qr_u8)dark;
        }
    }
}

static inline void qr_draw_format_bits(qr_u8 *mod, qr_u32 dim, qr_u32 fmt15) {
    /* Copy 1: around top-left finder */
    static const qr_u8 r1[15] = { 8u,8u,8u,8u,8u,8u,8u,8u, 7u,5u,4u,3u,2u,1u,0u };
    static const qr_u8 c1[15] = { 0u,1u,2u,3u,4u,5u,7u,8u, 8u,8u,8u,8u,8u,8u,8u };
    for (qr_u32 i = 0u; i < 15u; i++) {
        qr_u8 bit = (qr_u8)((fmt15 >> (14u - i)) & 1u);
        mod[(qr_u32)r1[i] * dim + (qr_u32)c1[i]] = bit;
    }
    /* Copy 2: bottom-left column (bits 14..8 -> dim-1..dim-7) & top-right row (bits 7..0 -> dim-8..dim-1) */
    for (qr_u32 i = 0u; i < 7u; i++) {
        qr_u8 bit = (qr_u8)((fmt15 >> (14u - i)) & 1u);
        mod[(dim - 1u - i) * dim + 8u] = bit;
    }
    for (qr_u32 i = 0u; i < 8u; i++) {
        qr_u8 bit = (qr_u8)((fmt15 >> (7u - i)) & 1u);
        mod[8u * dim + (dim - 8u + i)] = bit;
    }
}

/* =========================================================================
 * ISO/IEC 18004 Pure-Integer QR Code Encoder (Version 1-3, Byte Mode, EC-L)
 * ========================================================================= */
static inline int qrlb_encode_text(const char *text, qr_u32 text_len, struct qrlb_matrix *out) {
    if (!text || !out || text_len == 0u || text_len > QRLB_MAX_PAYLOAD) return 0;

    /* Pick smallest version V1..V3 that fits byte mode (4b mode + 8b len + 8b*N + 4b term) at EC-L */
    qr_u32 ver = 0u;
    if (text_len <= 17u)      ver = 1u;
    else if (text_len <= 32u) ver = 2u;
    else if (text_len <= 53u) ver = 3u;
    else return 0;

    qr_u32 dim = 17u + 4u * ver;
    struct qr_ver_ecl_spec sp = qr_get_spec(ver, QRLB_ECL_L);

    /* Pack data codewords: 0100 (byte mode), 8-bit length, payload bytes, terminator + pad 0xEC/0x11 */
    qr_u8 cw[QRLB_MAX_CODEWORDS];
    qrlb_zero(cw, (qr_u32)sizeof(cw));
    qr_u32 bit_pos = 0u;

    #define QR_PUT_BITS(val, nbits) do { \
        for (qr_i32 _bi = (qr_i32)(nbits) - 1; _bi >= 0; _bi--) { \
            if (((val) >> (qr_u32)_bi) & 1u) { \
                cw[bit_pos >> 3u] |= (qr_u8)(1u << (7u - (bit_pos & 7u))); \
            } \
            bit_pos++; \
        } \
    } while (0)

    QR_PUT_BITS(0x4u, 4u);
    QR_PUT_BITS(text_len, 8u);
    for (qr_u32 i = 0u; i < text_len; i++) {
        QR_PUT_BITS((qr_u8)text[i], 8u);
    }
    qr_u32 cap_bits = (qr_u32)sp.data_cw * 8u;
    qr_u32 term = cap_bits - bit_pos;
    if (term > 4u) term = 4u;
    bit_pos += term;
    if (bit_pos & 7u) bit_pos = (bit_pos + 7u) & ~7u;
    qr_u32 byte_idx = bit_pos >> 3u;
    qr_u32 pad_flip = 0u;
    while (byte_idx < sp.data_cw) {
        cw[byte_idx++] = (pad_flip == 0u) ? 0xECu : 0x11u;
        pad_flip ^= 1u;
    }
    #undef QR_PUT_BITS

    /* Append GF(256) Reed-Solomon ECC bytes (single block for V1-L, V2-L, V3-L) */
    qr_rs_encode(cw, sp.data_cw, cw + sp.data_cw, sp.ecc_per_blk);

    /* Build base function patterns */
    qr_u8 base_mod[QRLB_MAX_DIM * QRLB_MAX_DIM];
    qrlb_zero(base_mod, (qr_u32)sizeof(base_mod));
    qr_draw_finder(base_mod, dim, 0u, 0u);
    qr_draw_finder(base_mod, dim, 0u, dim - 7u);
    qr_draw_finder(base_mod, dim, dim - 7u, 0u);
    for (qr_u32 i = 8u; i < dim - 8u; i++) {
        qr_u8 t = (qr_u8)((i & 1u) == 0u ? 1u : 0u);
        base_mod[6u * dim + i] = t;
        base_mod[i * dim + 6u] = t;
    }
    if (ver == 2u || ver == 3u) {
        qr_u32 ac = (ver == 2u) ? 18u : 22u;
        for (qr_i32 dr = -2; dr <= 2; dr++) {
            for (qr_i32 dc = -2; dc <= 2; dc++) {
                int dark = (dr == -2 || dr == 2 || dc == -2 || dc == 2 || (dr == 0 && dc == 0)) ? 1 : 0;
                base_mod[(qr_u32)((qr_i32)ac + dr) * dim + (qr_u32)((qr_i32)ac + dc)] = (qr_u8)dark;
            }
        }
    }
    base_mod[(dim - 8u) * dim + 8u] = 1u; /* Fixed dark module */

    /* Evaluate masks 0..7 and select lowest penalty (balance + runs + 2x2 blocks) */
    qr_u32 best_pen  = 0xFFFFFFFFu;
    qr_u32 best_mask = 0u;
    qr_u8  cand[QRLB_MAX_DIM * QRLB_MAX_DIM];

    for (qr_u32 mask = 0u; mask < 8u; mask++) {
        qrlb_copy(cand, base_mod, dim * dim);
        qr_u32 total_bits = (qr_u32)sp.total_cw * 8u;
        qr_u32 bi = 0u;
        int upward = 1;
        for (qr_i32 col = (qr_i32)dim - 1; col >= 0; col -= 2) {
            if (col == 6) col--;
            for (qr_u32 step = 0u; step < dim; step++) {
                qr_u32 r = upward ? (dim - 1u - step) : step;
                for (qr_u32 dc = 0u; dc < 2u; dc++) {
                    qr_u32 c = (qr_u32)col - dc;
                    if (qr_is_function_mod(ver, dim, r, c)) continue;
                    qr_u8 bit = 0u;
                    if (bi < total_bits) {
                        bit = (qr_u8)((cw[bi >> 3u] >> (7u - (bi & 7u))) & 1u);
                        bi++;
                    }
                    if (qr_mask_bit(mask, r, c)) bit ^= 1u;
                    cand[r * dim + c] = bit;
                }
            }
            upward ^= 1;
        }
        qr_draw_format_bits(cand, dim, qr_format_encode(QRLB_ECL_L, mask));

        /* Penalty score: dark/light balance + 2x2 uniform blocks + long runs */
        qr_u32 dark_cnt = 0u, pen = 0u;
        for (qr_u32 r = 0u; r < dim; r++) {
            qr_u32 run_h = 1u, run_v = 1u;
            for (qr_u32 c = 0u; c < dim; c++) {
                qr_u8 v = cand[r * dim + c];
                dark_cnt += v;
                if (c > 0u) {
                    if (v == cand[r * dim + (c - 1u)]) { run_h++; if (run_h == 5u) pen += 3u; else if (run_h > 5u) pen++; }
                    else run_h = 1u;
                    if (cand[c * dim + r] == cand[(c - 1u) * dim + r]) { run_v++; if (run_v == 5u) pen += 3u; else if (run_v > 5u) pen++; }
                    else run_v = 1u;
                }
                if (r + 1u < dim && c + 1u < dim) {
                    if (v == cand[r * dim + c + 1u] && v == cand[(r + 1u) * dim + c] && v == cand[(r + 1u) * dim + c + 1u]) {
                        pen += 3u;
                    }
                }
            }
        }
        qr_i32 diff = (qr_i32)(dark_cnt * 2u) - (qr_i32)(dim * dim);
        if (diff < 0) diff = -diff;
        pen += (qr_u32)diff;

        if (pen < best_pen) {
            best_pen  = pen;
            best_mask = mask;
            qrlb_copy(out->mod, cand, dim * dim);
        }
    }

    out->ver  = (qr_u8)ver;
    out->dim  = (qr_u8)dim;
    out->ecl  = (qr_u8)QRLB_ECL_L;
    out->mask = (qr_u8)best_mask;
    return 1;
}

/* =========================================================================
 * ISO/IEC 18004 Pure-Integer QR Matrix Decoder (V1-V3, L/M/Q/H + RS Correct)
 * ========================================================================= */
static inline int qrlb_decode_matrix(const struct qrlb_matrix *m, struct qrlb_decode_result *out) {
    if (!m || !out) return 0;
    qrlb_zero(out, (qr_u32)sizeof(*out));
    qr_u32 dim = m->dim;
    qr_u32 ver = 0u;
    if (dim == 21u)      ver = 1u;
    else if (dim == 25u) ver = 2u;
    else if (dim == 29u) ver = 3u;
    else return 0;

    /* Read both 15-bit format strips */
    static const qr_u8 r1[15] = { 8u,8u,8u,8u,8u,8u,8u,8u, 7u,5u,4u,3u,2u,1u,0u };
    static const qr_u8 c1[15] = { 0u,1u,2u,3u,4u,5u,7u,8u, 8u,8u,8u,8u,8u,8u,8u };
    qr_u32 fmt_a = 0u, fmt_b = 0u;
    for (qr_u32 i = 0u; i < 15u; i++) {
        fmt_a = (fmt_a << 1u) | (m->mod[(qr_u32)r1[i] * dim + (qr_u32)c1[i]] & 1u);
    }
    for (qr_u32 i = 0u; i < 7u; i++) {
        fmt_b = (fmt_b << 1u) | (m->mod[(dim - 1u - i) * dim + 8u] & 1u);
    }
    for (qr_u32 i = 0u; i < 8u; i++) {
        fmt_b = (fmt_b << 1u) | (m->mod[8u * dim + (dim - 8u + i)] & 1u);
    }

    qr_u32 ecl = 0u, mask = 0u;
    if (!qr_format_decode(fmt_a, &ecl, &mask)) {
        if (!qr_format_decode(fmt_b, &ecl, &mask)) return 0;
    }

    struct qr_ver_ecl_spec sp = qr_get_spec(ver, ecl);
    if (sp.total_cw == 0u || sp.nblocks == 0u) return 0;

    /* Extract raw interleaved codewords in ISO zig-zag order */
    qr_u8 raw_cw[QRLB_MAX_CODEWORDS];
    qrlb_zero(raw_cw, (qr_u32)sizeof(raw_cw));
    qr_u32 total_bits = (qr_u32)sp.total_cw * 8u;
    qr_u32 bi = 0u;
    int upward = 1;
    for (qr_i32 col = (qr_i32)dim - 1; col >= 0 && bi < total_bits; col -= 2) {
        if (col == 6) col--;
        for (qr_u32 step = 0u; step < dim && bi < total_bits; step++) {
            qr_u32 r = upward ? (dim - 1u - step) : step;
            for (qr_u32 dc = 0u; dc < 2u && bi < total_bits; dc++) {
                qr_u32 c = (qr_u32)col - dc;
                if (qr_is_function_mod(ver, dim, r, c)) continue;
                qr_u8 bit = (qr_u8)(m->mod[r * dim + c] & 1u);
                if (qr_mask_bit(mask, r, c)) bit ^= 1u;
                if (bit) raw_cw[bi >> 3u] |= (qr_u8)(1u << (7u - (bi & 7u)));
                bi++;
            }
        }
        upward ^= 1;
    }

    /* De-interleave blocks & run GF(256) Reed-Solomon error correction */
    qr_u8 data_bytes[QRLB_MAX_CODEWORDS];
    qr_u32 data_out_pos = 0u;
    qr_u32 total_fixed  = 0u;
    qr_u32 nb           = sp.nblocks;
    qr_u32 d_per_blk    = sp.data_cw / nb;
    qr_u32 e_per_blk    = sp.ecc_per_blk;

    for (qr_u32 b = 0u; b < nb; b++) {
        qr_u8 blk[QRLB_MAX_CODEWORDS];
        for (qr_u32 i = 0u; i < d_per_blk; i++) {
            blk[i] = raw_cw[i * nb + b];
        }
        for (qr_u32 i = 0u; i < e_per_blk; i++) {
            blk[d_per_blk + i] = raw_cw[sp.data_cw + i * nb + b];
        }
        qr_i32 fixed = qr_rs_decode(blk, d_per_blk + e_per_blk, e_per_blk);
        if (fixed < 0) return 0;
        total_fixed += (qr_u32)fixed;
        for (qr_u32 i = 0u; i < d_per_blk; i++) {
            data_bytes[data_out_pos++] = blk[i];
        }
    }

    /* Parse bitstream segments (supports Byte mode 0100 & Alphanumeric mode 0010 & Numeric 0001) */
    qr_u32 dp = 0u;
    qr_u32 dbits = data_out_pos * 8u;
    qr_u32 plen = 0u;

    #define QR_GET_BITS(nbits, dst_var) do { \
        qr_u32 _v = 0u; \
        if (dp + (nbits) > dbits) return 0; \
        for (qr_u32 _k = 0u; _k < (nbits); _k++) { \
            _v = (_v << 1u) | ((data_bytes[dp >> 3u] >> (7u - (dp & 7u))) & 1u); \
            dp++; \
        } \
        (dst_var) = _v; \
    } while (0)

    static const char k_alnum[46] = "0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZ $%*+-./:";

    while (dp + 4u <= dbits) {
        qr_u32 mode = 0u;
        QR_GET_BITS(4u, mode);
        if (mode == 0u) break; /* Terminator */
        if (mode == 4u) {
            /* Byte mode */
            qr_u32 cnt = 0u;
            QR_GET_BITS(8u, cnt);
            if (cnt == 0u || plen + cnt > QRLB_MAX_PAYLOAD) return 0;
            for (qr_u32 i = 0u; i < cnt; i++) {
                qr_u32 ch = 0u;
                QR_GET_BITS(8u, ch);
                if (ch < 0x20u || ch > 0x7Eu) return 0; /* Printable ASCII safety gate */
                out->payload[plen++] = (char)ch;
            }
        } else if (mode == 2u) {
            /* Alphanumeric mode (9-bit count for V1..V9) */
            qr_u32 cnt = 0u;
            QR_GET_BITS(9u, cnt);
            if (cnt == 0u || plen + cnt > QRLB_MAX_PAYLOAD) return 0;
            while (cnt >= 2u) {
                qr_u32 pair = 0u;
                QR_GET_BITS(11u, pair);
                if (pair >= 45u * 45u) return 0;
                out->payload[plen++] = k_alnum[pair / 45u];
                out->payload[plen++] = k_alnum[pair % 45u];
                cnt -= 2u;
            }
            if (cnt == 1u) {
                qr_u32 single = 0u;
                QR_GET_BITS(6u, single);
                if (single >= 45u) return 0;
                out->payload[plen++] = k_alnum[single];
            }
        } else if (mode == 1u) {
            /* Numeric mode (10-bit count for V1..V9) */
            qr_u32 cnt = 0u;
            QR_GET_BITS(10u, cnt);
            if (cnt == 0u || plen + cnt > QRLB_MAX_PAYLOAD) return 0;
            while (cnt >= 3u) {
                qr_u32 tri = 0u;
                QR_GET_BITS(10u, tri);
                if (tri > 999u) return 0;
                out->payload[plen++] = (char)('0' + (tri / 100u));
                out->payload[plen++] = (char)('0' + ((tri / 10u) % 10u));
                out->payload[plen++] = (char)('0' + (tri % 10u));
                cnt -= 3u;
            }
            if (cnt == 2u) {
                qr_u32 two = 0u;
                QR_GET_BITS(7u, two);
                if (two > 99u) return 0;
                out->payload[plen++] = (char)('0' + (two / 10u));
                out->payload[plen++] = (char)('0' + (two % 10u));
            } else if (cnt == 1u) {
                qr_u32 one = 0u;
                QR_GET_BITS(4u, one);
                if (one > 9u) return 0;
                out->payload[plen++] = (char)('0' + one);
            }
        } else {
            return 0;
        }
    }
    #undef QR_GET_BITS

    if (plen == 0u) return 0;
    out->payload[plen]    = '\0';
    out->payload_len      = plen;
    out->ver              = ver;
    out->ecl              = ecl;
    out->mask             = mask;
    out->rs_errors_fixed  = total_fixed;
    out->ok               = 1u;
    return 1;
}

/* =========================================================================
 * Pure-Integer Optical Finder-Pattern Detector + Perspective/Affine Sampler
 * (Operates directly on 320x180 8-bit luma frame — 0 FP/SIMD, 0 malloc!)
 * ========================================================================= */
struct qr_finder_cand {
    qr_i32 cx_q8;    /* center X * 256 */
    qr_i32 cy_q8;    /* center Y * 256 */
    qr_i32 mod_q8;   /* estimated module size * 256 */
    qr_u32 count;    /* merged hits */
};

#define QRLB_MAX_FINDERS 16u

static inline int qr_check_11311_ratio(const qr_u32 st[5]) {
    qr_u32 total = st[0] + st[1] + st[2] + st[3] + st[4];
    if (total < 7u) return 0;
    /* module size in Q8: total * 256 / 7; tolerance = 55% of module size */
    qr_u32 m_q8 = (total << 8u) / 7u;
    qr_u32 tol  = (m_q8 * 140u) >> 8u; /* ~0.55 module */
    if (tol < 128u) tol = 128u;
    static const qr_u32 mult[5] = { 1u, 1u, 3u, 1u, 1u };
    for (qr_u32 k = 0u; k < 5u; k++) {
        qr_u32 v_q8 = st[k] << 8u;
        qr_u32 exp  = m_q8 * mult[k];
        qr_u32 diff = (v_q8 >= exp) ? (v_q8 - exp) : (exp - v_q8);
        qr_u32 t_k  = (k == 2u) ? (tol * 2u) : tol;
        if (diff > t_k) return 0;
    }
    return 1;
}

/* Adaptive local tile threshold (20x12 tiles of 16x15 pixels over 320x180) */
static inline void qr_binarize_adaptive(const qr_u8 *luma, qr_u32 w, qr_u32 h, qr_u8 *bin) {
    /* Compute 20x12 tile midpoints + contrast flags (max 320/16 = 20, 180/15 = 12) */
    qr_u8 tile_thr[12][20];
    qr_u8 tile_has_c[12][20];
    qr_u32 tw = (w + 15u) / 16u;
    qr_u32 th = (h + 14u) / 15u;
    if (tw > 20u) tw = 20u;
    if (th > 12u) th = 12u;

    qr_u32 gmin = 255u, gmax = 0u;
    for (qr_u32 ty = 0u; ty < th; ty++) {
        qr_u32 y0 = ty * 15u;
        qr_u32 y1 = (y0 + 15u <= h) ? (y0 + 15u) : h;
        for (qr_u32 tx = 0u; tx < tw; tx++) {
            qr_u32 x0 = tx * 16u;
            qr_u32 x1 = (x0 + 16u <= w) ? (x0 + 16u) : w;
            qr_u32 mn = 255u, mx = 0u, sum = 0u, cnt = 0u;
            for (qr_u32 y = y0; y < y1; y++) {
                const qr_u8 *row = luma + y * w;
                for (qr_u32 x = x0; x < x1; x++) {
                    qr_u8 v = row[x];
                    if (v < mn) mn = v;
                    if (v > mx) mx = v;
                    sum += v;
                    cnt++;
                }
            }
            if (mn < gmin) gmin = mn;
            if (mx > gmax) gmax = mx;
            if (mx - mn >= 32u) {
                tile_thr[ty][tx]   = (qr_u8)((mn + mx) >> 1u);
                tile_has_c[ty][tx] = 1u;
            } else {
                tile_thr[ty][tx]   = (qr_u8)((cnt > 0u) ? (sum / cnt) : 128u);
                tile_has_c[ty][tx] = 0u;
            }
        }
    }
    qr_u32 gmid = (gmax > gmin) ? ((gmin + gmax) >> 1u) : 128u;

    /* Smooth thresholds over contrast-bearing tiles in 3x3 neighborhood so uniform borders never skew QR ink */
    for (qr_u32 y = 0u; y < h; y++) {
        qr_u32 ty = y / 15u;
        if (ty >= th) ty = th - 1u;
        const qr_u8 *lrow = luma + y * w;
        qr_u8 *brow = bin + y * w;
        for (qr_u32 x = 0u; x < w; x++) {
            qr_u32 tx = x / 16u;
            if (tx >= tw) tx = tw - 1u;
            qr_u32 sc = 0u, nc = 0u;
            qr_u32 ylo = (ty > 0u) ? (ty - 1u) : 0u;
            qr_u32 yhi = (ty + 1u < th) ? (ty + 1u) : (th - 1u);
            qr_u32 xlo = (tx > 0u) ? (tx - 1u) : 0u;
            qr_u32 xhi = (tx + 1u < tw) ? (tx + 1u) : (tw - 1u);
            for (qr_u32 ky = ylo; ky <= yhi; ky++) {
                for (qr_u32 kx = xlo; kx <= xhi; kx++) {
                    if (tile_has_c[ky][kx]) {
                        sc += tile_thr[ky][kx];
                        nc++;
                    }
                }
            }
            qr_u32 thr = (nc > 0u) ? (sc / nc) : gmid;
            brow[x] = (lrow[x] < thr) ? 1u : 0u; /* 1 = dark/black */
        }
    }
}

static inline int qr_cross_check_vertical(const qr_u8 *bin, qr_u32 w, qr_u32 h,
                                          qr_u32 cx, qr_u32 sy, qr_u32 max_run,
                                          qr_i32 *out_cy_q8, qr_i32 *out_vmod_q8) {
    qr_u32 st[5] = { 0u, 0u, 0u, 0u, 0u };
    qr_i32 y = (qr_i32)sy;
    if (cx >= w || sy >= h || bin[sy * w + cx] == 0u) return 0;

    /* Count up from sy */
    while (y >= 0 && bin[(qr_u32)y * w + cx] == 1u) { st[2]++; y--; }
    if (y < 0) return 0;
    while (y >= 0 && bin[(qr_u32)y * w + cx] == 0u && st[1] <= max_run) { st[1]++; y--; }
    if (y < 0 || st[1] > max_run) return 0;
    while (y >= 0 && bin[(qr_u32)y * w + cx] == 1u && st[0] <= max_run) { st[0]++; y--; }
    if (st[0] == 0u || st[0] > max_run) return 0;

    /* Count down from sy+1 */
    y = (qr_i32)sy + 1;
    while (y < (qr_i32)h && bin[(qr_u32)y * w + cx] == 1u) { st[2]++; y++; }
    if (y >= (qr_i32)h) return 0;
    while (y < (qr_i32)h && bin[(qr_u32)y * w + cx] == 0u && st[3] <= max_run) { st[3]++; y++; }
    if (y >= (qr_i32)h || st[3] > max_run) return 0;
    while (y < (qr_i32)h && bin[(qr_u32)y * w + cx] == 1u && st[4] <= max_run) { st[4]++; y++; }
    if (st[4] == 0u || st[4] > max_run) return 0;

    if (!qr_check_11311_ratio(st)) return 0;
    qr_u32 total = st[0] + st[1] + st[2] + st[3] + st[4];
    /* y is now 1 past the bottom of st[4] */
    qr_i32 cy_q8 = ((y - (qr_i32)st[4] - (qr_i32)st[3]) << 8) - ((qr_i32)st[2] << 7);
    if (out_cy_q8)   *out_cy_q8   = cy_q8;
    if (out_vmod_q8) *out_vmod_q8 = (qr_i32)((total << 8u) / 7u);
    return 1;
}

static inline int qr_cross_check_horizontal(const qr_u8 *bin, qr_u32 w, qr_u32 h,
                                            qr_u32 sx, qr_u32 cy, qr_u32 max_run,
                                            qr_i32 *out_cx_q8, qr_i32 *out_hmod_q8) {
    qr_u32 st[5] = { 0u, 0u, 0u, 0u, 0u };
    if (sx >= w || cy >= h || bin[cy * w + sx] == 0u) return 0;
    const qr_u8 *row = bin + cy * w;
    qr_i32 x = (qr_i32)sx;
    while (x >= 0 && row[x] == 1u) { st[2]++; x--; }
    if (x < 0) return 0;
    while (x >= 0 && row[x] == 0u && st[1] <= max_run) { st[1]++; x--; }
    if (x < 0 || st[1] > max_run) return 0;
    while (x >= 0 && row[x] == 1u && st[0] <= max_run) { st[0]++; x--; }
    if (st[0] == 0u || st[0] > max_run) return 0;

    x = (qr_i32)sx + 1;
    while (x < (qr_i32)w && row[x] == 1u) { st[2]++; x++; }
    if (x >= (qr_i32)w) return 0;
    while (x < (qr_i32)w && row[x] == 0u && st[3] <= max_run) { st[3]++; x++; }
    if (x >= (qr_i32)w || st[3] > max_run) return 0;
    while (x < (qr_i32)w && row[x] == 1u && st[4] <= max_run) { st[4]++; x++; }
    if (st[4] == 0u || st[4] > max_run) return 0;

    if (!qr_check_11311_ratio(st)) return 0;
    qr_u32 total = st[0] + st[1] + st[2] + st[3] + st[4];
    qr_i32 cx_q8 = ((x - (qr_i32)st[4] - (qr_i32)st[3]) << 8) - ((qr_i32)st[2] << 7);
    if (out_cx_q8)   *out_cx_q8   = cx_q8;
    if (out_hmod_q8) *out_hmod_q8 = (qr_i32)((total << 8u) / 7u);
    return 1;
}

static inline void qr_add_finder_cand(struct qr_finder_cand *cands, qr_u32 *ncands,
                                      qr_i32 cx_q8, qr_i32 cy_q8, qr_i32 mod_q8) {
    qr_i32 tol = (mod_q8 * 3) / 2;
    if (tol < 512) tol = 512;
    for (qr_u32 i = 0u; i < *ncands; i++) {
        qr_i32 dx = cands[i].cx_q8 - cx_q8; if (dx < 0) dx = -dx;
        qr_i32 dy = cands[i].cy_q8 - cy_q8; if (dy < 0) dy = -dy;
        qr_i32 dm = cands[i].mod_q8 - mod_q8; if (dm < 0) dm = -dm;
        if (dx <= tol && dy <= tol && dm <= mod_q8) {
            qr_u32 c = cands[i].count;
            cands[i].cx_q8  = (qr_i32)(((qr_i64)cands[i].cx_q8  * (qr_i64)c + (qr_i64)cx_q8)  / (qr_i64)(c + 1u));
            cands[i].cy_q8  = (qr_i32)(((qr_i64)cands[i].cy_q8  * (qr_i64)c + (qr_i64)cy_q8)  / (qr_i64)(c + 1u));
            cands[i].mod_q8 = (qr_i32)(((qr_i64)cands[i].mod_q8 * (qr_i64)c + (qr_i64)mod_q8) / (qr_i64)(c + 1u));
            cands[i].count  = c + 1u;
            return;
        }
    }
    if (*ncands < QRLB_MAX_FINDERS) {
        cands[*ncands].cx_q8  = cx_q8;
        cands[*ncands].cy_q8  = cy_q8;
        cands[*ncands].mod_q8 = mod_q8;
        cands[*ncands].count  = 1u;
        (*ncands)++;
    }
}

static inline qr_u32 qr_detect_finders(const qr_u8 *bin, qr_u32 w, qr_u32 h,
                                       struct qr_finder_cand *cands) {
    qr_u32 ncands = 0u;
    for (qr_u32 y = 1u; y < h - 1u; y += 2u) {
        const qr_u8 *row = bin + y * w;
        qr_u32 st[5] = { 0u, 0u, 0u, 0u, 0u };
        qr_u32 cur = 0u;
        for (qr_u32 x = 0u; x < w; x++) {
            if (row[x] == 1u) {
                if ((cur & 1u) == 1u) cur++;
                st[cur]++;
            } else {
                if ((cur & 1u) == 0u) {
                    if (cur == 4u) {
                        if (qr_check_11311_ratio(st)) {
                            qr_u32 total = st[0] + st[1] + st[2] + st[3] + st[4];
                            qr_i32 est_cx_q8 = ((qr_i32)(x - st[4] - st[3]) << 8) - ((qr_i32)st[2] << 7);
                            qr_u32 est_cx = (est_cx_q8 > 0) ? (qr_u32)(est_cx_q8 >> 8) : 0u;
                            qr_i32 cy_q8 = 0, vmod_q8 = 0;
                            if (qr_cross_check_vertical(bin, w, h, est_cx, y, st[2], &cy_q8, &vmod_q8)) {
                                qr_u32 cy_i = (cy_q8 > 0) ? (qr_u32)(cy_q8 >> 8) : 0u;
                                qr_i32 cx_q8 = 0, hmod_q8 = 0;
                                if (qr_cross_check_horizontal(bin, w, h, est_cx, cy_i, st[2], &cx_q8, &hmod_q8)) {
                                    qr_i32 m_q8 = (vmod_q8 + hmod_q8 + (qr_i32)((total << 8u) / 7u)) / 3;
                                    qr_add_finder_cand(cands, &ncands, cx_q8, cy_q8, m_q8);
                                }
                            }
                        }
                        st[0] = st[2]; st[1] = st[3]; st[2] = st[4];
                        st[3] = 1u;    st[4] = 0u;
                        cur = 3u;
                    } else {
                        cur++;
                        st[cur]++;
                    }
                } else {
                    st[cur]++;
                }
            }
        }
    }

    /* Sort candidates descending by hit count (insertion sort, <= 16 items) */
    for (qr_u32 i = 1u; i < ncands; i++) {
        struct qr_finder_cand key = cands[i];
        qr_i32 j = (qr_i32)i - 1;
        while (j >= 0 && cands[j].count < key.count) {
            cands[j + 1] = cands[j];
            j--;
        }
        cands[j + 1] = key;
    }
    return ncands;
}

/* Sample a QR matrix of dimension `dim` from binary image `bin` using affine/projective basis
 * defined by finder centers TL=(3.5,3.5), TR=(dim-3.5,3.5), BL=(3.5,dim-3.5) and optional BR! */
static inline void qr_sample_grid(const qr_u8 *bin, qr_u32 w, qr_u32 h, qr_u32 dim,
                                  qr_i32 tl_x, qr_i32 tl_y,
                                  qr_i32 tr_x, qr_i32 tr_y,
                                  qr_i32 bl_x, qr_i32 bl_y,
                                  qr_i32 br_x, qr_i32 br_y,
                                  struct qrlb_matrix *out) {
    out->dim = (qr_u8)dim;
    out->ver = (qr_u8)((dim - 17u) / 4u);
    /* Span between finder centers in module units = dim - 7 */
    qr_i64 span = (qr_i64)(dim - 7u);
    /* Bilinear interpolation over module coordinates u = (c + 0.5 - 3.5) / span = (2*c - 6) / (2*span) */
    qr_i64 denom = 2LL * span;
    qr_i64 denom2 = denom * denom;

    for (qr_u32 r = 0u; r < dim; r++) {
        qr_i64 v_num = (qr_i64)(2 * (qr_i32)r - 6); /* in [-6 .. 2*dim - 8] */
        qr_i64 iv_num = denom - v_num;
        for (qr_u32 c = 0u; c < dim; c++) {
            qr_i64 u_num  = (qr_i64)(2 * (qr_i32)c - 6);
            qr_i64 iu_num = denom - u_num;

            /* Bilinear Q8 pixel coordinate */
            qr_i64 px_q8 = (iu_num * iv_num * (qr_i64)tl_x +
                            u_num  * iv_num * (qr_i64)tr_x +
                            iu_num * v_num  * (qr_i64)bl_x +
                            u_num  * v_num  * (qr_i64)br_x) / denom2;
            qr_i64 py_q8 = (iu_num * iv_num * (qr_i64)tl_y +
                            u_num  * iv_num * (qr_i64)tr_y +
                            iu_num * v_num  * (qr_i64)bl_y +
                            u_num  * v_num  * (qr_i64)br_y) / denom2;

            qr_i32 px = (qr_i32)((px_q8 + 128LL) >> 8);
            qr_i32 py = (qr_i32)((py_q8 + 128LL) >> 8);
            qr_u8 val = 0u;
            if (px >= 0 && px < (qr_i32)w && py >= 0 && py < (qr_i32)h) {
                val = bin[(qr_u32)py * w + (qr_u32)px];
            }
            out->mod[r * dim + c] = val;
        }
    }
}

/* Full end-to-end pure-integer optical QR decoder on a 320x180 8-bit luma frame!
 * `bin_scratch` must be at least `w * h` bytes (57,600 B, lives in lazy anon mmap off stack!). */
static inline int qrlb_scan_luma_frame(const qr_u8 *luma, qr_u32 w, qr_u32 h,
                                       qr_u8 *bin_scratch, struct qrlb_decode_result *out) {
    if (!luma || !bin_scratch || !out || w < 40u || h < 40u) return 0;
    qrlb_zero(out, (qr_u32)sizeof(*out));

    qr_binarize_adaptive(luma, w, h, bin_scratch);

    struct qr_finder_cand cands[QRLB_MAX_FINDERS];
    qr_u32 nc = qr_detect_finders(bin_scratch, w, h, cands);
    if (nc < 3u) return 0;

    /* Try top triples (up to first 6 candidates -> at most 20 triples) */
    qr_u32 lim = (nc > 6u) ? 6u : nc;
    struct qrlb_matrix mat;

    for (qr_u32 i = 0u; i < lim; i++) {
        for (qr_u32 j = i + 1u; j < lim; j++) {
            for (qr_u32 k = j + 1u; k < lim; k++) {
                /* Compute squared distances between the 3 finder centers */
                qr_i64 dx_ij = cands[i].cx_q8 - cands[j].cx_q8;
                qr_i64 dy_ij = cands[i].cy_q8 - cands[j].cy_q8;
                qr_i64 d2_ij = dx_ij * dx_ij + dy_ij * dy_ij;

                qr_i64 dx_jk = cands[j].cx_q8 - cands[k].cx_q8;
                qr_i64 dy_jk = cands[j].cy_q8 - cands[k].cy_q8;
                qr_i64 d2_jk = dx_jk * dx_jk + dy_jk * dy_jk;

                qr_i64 dx_ki = cands[k].cx_q8 - cands[i].cx_q8;
                qr_i64 dy_ki = cands[k].cy_q8 - cands[i].cy_q8;
                qr_i64 d2_ki = dx_ki * dx_ki + dy_ki * dy_ki;

                /* Longest side is hypotenuse TR <-> BL; opposite vertex is TL! */
                qr_u32 tl, a, b;
                if (d2_jk >= d2_ij && d2_jk >= d2_ki)      { tl = i; a = j; b = k; }
                else if (d2_ki >= d2_ij && d2_ki >= d2_jk) { tl = j; a = i; b = k; }
                else                                        { tl = k; a = i; b = j; }

                /* Cross product (a - tl) x (b - tl) > 0 => a is TR, b is BL (screen Y down!) */
                qr_i64 ax = cands[a].cx_q8 - cands[tl].cx_q8;
                qr_i64 ay = cands[a].cy_q8 - cands[tl].cy_q8;
                qr_i64 bx = cands[b].cx_q8 - cands[tl].cx_q8;
                qr_i64 by = cands[b].cy_q8 - cands[tl].cy_q8;
                qr_i64 cross = ax * by - ay * bx;
                qr_u32 tr = (cross > 0LL) ? a : b;
                qr_u32 bl = (cross > 0LL) ? b : a;
                if (cross == 0LL) continue;

                qr_i32 tl_x = cands[tl].cx_q8, tl_y = cands[tl].cy_q8;
                qr_i32 tr_x = cands[tr].cx_q8, tr_y = cands[tr].cy_q8;
                qr_i32 bl_x = cands[bl].cx_q8, bl_y = cands[bl].cy_q8;
                qr_i32 br_x = tr_x + bl_x - tl_x;
                qr_i32 br_y = tr_y + bl_y - tl_y;

                /* Estimate dimension from average finder-center distance / avg module size */
                qr_u32 d_tr = qrlb_isqrt((qr_u64)((qr_i64)(tr_x - tl_x) * (tr_x - tl_x) + (qr_i64)(tr_y - tl_y) * (tr_y - tl_y)));
                qr_u32 d_bl = qrlb_isqrt((qr_u64)((qr_i64)(bl_x - tl_x) * (bl_x - tl_x) + (qr_i64)(bl_y - tl_y) * (bl_y - tl_y)));
                qr_i32 avg_m = (cands[tl].mod_q8 + cands[tr].mod_q8 + cands[bl].mod_q8) / 3;
                if (avg_m < 128) continue;
                qr_u32 est_dim = ((d_tr + d_bl) / (2u * (qr_u32)avg_m)) + 7u;

                /* Order candidate versions {21, 25, 29} by proximity to est_dim */
                static const qr_u32 dims_all[3] = { 21u, 25u, 29u };
                qr_u32 order[3] = { 0u, 1u, 2u };
                for (qr_u32 p = 0u; p < 3u; p++) {
                    for (qr_u32 q = p + 1u; q < 3u; q++) {
                        qr_u32 dp = (dims_all[order[p]] >= est_dim) ? (dims_all[order[p]] - est_dim) : (est_dim - dims_all[order[p]]);
                        qr_u32 dq = (dims_all[order[q]] >= est_dim) ? (dims_all[order[q]] - est_dim) : (est_dim - dims_all[order[q]]);
                        if (dq < dp) { qr_u32 tmp = order[p]; order[p] = order[q]; order[q] = tmp; }
                    }
                }

                for (qr_u32 di = 0u; di < 3u; di++) {
                    qr_u32 dim = dims_all[order[di]];
                    /* Try nominal affine BR first, then slight +-0.5 module nudges for perspective robustness */
                    static const qr_i32 nudge[5][2] = { {0,0}, {1,0}, {-1,0}, {0,1}, {0,-1} };
                    for (qr_u32 ni = 0u; ni < 5u; ni++) {
                        qr_i32 nx = br_x + (nudge[ni][0] * avg_m) / 2;
                        qr_i32 ny = br_y + (nudge[ni][1] * avg_m) / 2;
                        qr_sample_grid(bin_scratch, w, h, dim, tl_x, tl_y, tr_x, tr_y, bl_x, bl_y, nx, ny, &mat);
                        if (qrlb_decode_matrix(&mat, out)) {
                            return 1;
                        }
                    }
                }
            }
        }
    }
    return 0;
}

/* =========================================================================
 * GoPro Labs-Style Cinema Command Parser (`!T<unix_ms>`, `!S<R>/<S>/<T>`, `!C<tag>`)
 * ========================================================================= */
static inline int qrlb_parse_command(const char *s, struct qrlb_parsed_cmd *out) {
    if (!s || !out) return 0;
    qrlb_zero(out, (qr_u32)sizeof(*out));
    qr_u32 i = 0u;
    while (s[i] != '\0') {
        if (s[i] != '!') { i++; continue; }
        i++;
        char cmd = s[i];
        if (cmd == '\0') break;
        i++;
        if (cmd == 'T' || cmd == 't') {
            qr_u64 val = 0ULL;
            qr_u32 nd  = 0u;
            while (s[i] >= '0' && s[i] <= '9' && nd < 16u) {
                val = val * 10ULL + (qr_u64)(s[i] - '0');
                nd++;
                i++;
            }
            if (nd >= 9u) {
                /* Accept 10-digit unix seconds (-> *1000) or 13-digit unix ms */
                if (nd <= 10u) val *= 1000ULL;
                out->epoch_ms = val;
                out->flags |= QRLB_CMD_HAS_TC;
            }
        } else if (cmd == 'S' || cmd == 's') {
            qr_u32 r = 0u, sc = 0u, tk = 0u;
            qr_u32 r_letter = 0u, r_digits = 0u, r_has_digits = 0u;
            /* Field 1 (Roll): optional letter prefix (A..Z -> 1..26) + optional digits (A001->1, B002->2, B->2, 01->1) */
            if (s[i] >= 'A' && s[i] <= 'Z') {
                r_letter = (qr_u32)(s[i] - 'A') + 1u;
                i++;
            } else if (s[i] >= 'a' && s[i] <= 'z') {
                r_letter = (qr_u32)(s[i] - 'a') + 1u;
                i++;
            }
            while (s[i] >= '0' && s[i] <= '9') {
                if (r_digits < 10000u) r_digits = r_digits * 10u + (qr_u32)(s[i] - '0');
                r_has_digits = 1u;
                i++;
            }
            while (s[i] != '\0' && s[i] != '/' && s[i] != '-' && s[i] != ':' && s[i] != '!' && s[i] != ' ') i++;
            r = r_has_digits ? r_digits : r_letter;

            int have_sep1 = 0, have_sep2 = 0;
            if (s[i] == '/' || s[i] == '-' || s[i] == ':') { have_sep1 = 1; i++; }

            /* Field 2 (Scene): digits + skip optional trailing letter suffix (e.g. 1A, 12B) */
            while (s[i] >= '0' && s[i] <= '9') {
                if (sc < 10000u) sc = sc * 10u + (qr_u32)(s[i] - '0');
                i++;
            }
            while (s[i] != '\0' && s[i] != '/' && s[i] != '-' && s[i] != ':' && s[i] != '!' && s[i] != ' ') i++;

            if (s[i] == '/' || s[i] == '-' || s[i] == ':') { have_sep2 = 1; i++; }

            /* Field 3 (Take): digits + skip optional trailing letter suffix (e.g. 05A) */
            while (s[i] >= '0' && s[i] <= '9') {
                if (tk < 10000u) tk = tk * 10u + (qr_u32)(s[i] - '0');
                i++;
            }
            while (s[i] != '\0' && s[i] != '!' && s[i] != ' ') i++;

            if (have_sep1 && have_sep2 &&
                r >= 1u && r <= 99u && sc >= 1u && sc <= 999u && tk >= 1u && tk <= 999u) {
                out->roll  = r;
                out->scene = sc;
                out->take  = tk;
                out->flags |= QRLB_CMD_HAS_SLATE;
            }
        } else if (cmd == 'C' || cmd == 'c') {
            qr_u32 k = 0u;
            while (s[i] != '\0' && s[i] != '!' && s[i] != ' ' && k < 15u) {
                char c = s[i];
                if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
                    (c >= '0' && c <= '9') || c == '_' || c == '-') {
                    out->preset[k++] = (c >= 'a' && c <= 'z') ? (char)(c - 32) : c;
                }
                i++;
            }
            out->preset[k] = '\0';
            if (k > 0u) out->flags |= QRLB_CMD_HAS_PRESET;
        }
    }
    return (out->flags != 0u) ? 1 : 0;
}

/* =========================================================================
 * Synthetic 320x180 Luma Renderer (for Row 5 Loopback Self-Test & Unit Tests)
 * ========================================================================= */
static inline void qrlb_render_matrix_to_luma(const struct qrlb_matrix *m,
                                              qr_u8 *luma, qr_u32 w, qr_u32 h,
                                              qr_u32 scale, qr_u8 dark_y, qr_u8 light_y) {
    if (!m || !luma || m->dim == 0u || scale == 0u) return;
    /* Fill background light */
    for (qr_u32 i = 0u; i < w * h; i++) luma[i] = light_y;
    qr_u32 qr_px = (qr_u32)m->dim * scale;
    if (qr_px + 8u > w || qr_px + 8u > h) return;
    qr_u32 ox = (w - qr_px) / 2u;
    qr_u32 oy = (h - qr_px) / 2u;
    for (qr_u32 r = 0u; r < (qr_u32)m->dim; r++) {
        for (qr_u32 c = 0u; c < (qr_u32)m->dim; c++) {
            qr_u8 yval = m->mod[r * m->dim + c] ? dark_y : light_y;
            for (qr_u32 dy = 0u; dy < scale; dy++) {
                qr_u8 *dst = luma + (oy + r * scale + dy) * w + (ox + c * scale);
                for (qr_u32 dx = 0u; dx < scale; dx++) dst[dx] = yval;
            }
        }
    }
}

/* =========================================================================
 * High-Contrast 640x480 OSD QR Card Renderer (RGBA4444 fmt=1 & ABGR8888 fmt=2)
 * ========================================================================= */
static inline void qrlb_osd_fill_rect(void *dst_virt, qr_u32 bmp_w, qr_u32 bmp_h,
                                      qr_u32 rowpx, qr_u32 fmt,
                                      qr_u32 x0, qr_u32 y0, qr_u32 rw, qr_u32 rh,
                                      qr_u16 px16, qr_u32 px32) {
    if (!dst_virt || x0 >= bmp_w || y0 >= bmp_h) return;
    qr_u32 x1 = (x0 + rw <= bmp_w) ? (x0 + rw) : bmp_w;
    qr_u32 y1 = (y0 + rh <= bmp_h) ? (y0 + rh) : bmp_h;
    if (fmt == 1u) {
        volatile qr_u16 *fb = (volatile qr_u16 *)dst_virt;
        for (qr_u32 y = y0; y < y1; y++) {
            volatile qr_u16 *row = fb + y * rowpx;
            for (qr_u32 x = x0; x < x1; x++) row[x] = px16;
        }
    } else if (fmt == 2u) {
        volatile qr_u32 *fb = (volatile qr_u32 *)dst_virt;
        for (qr_u32 y = y0; y < y1; y++) {
            volatile qr_u32 *row = fb + y * rowpx;
            for (qr_u32 x = x0; x < x1; x++) row[x] = px32;
        }
    }
}

/* Compact 5x7 uppercase/digits/punctuation bitmap font for OSD QR card caption bar */
static inline qr_u8 qrlb_font_col(char ch, qr_u32 col) {
    if (ch >= 'a' && ch <= 'z') ch = (char)(ch - 32);
    if (col >= 5u) return 0u;
    /* 0-9 (0..9), A-Z (10..35), space, ':', '.', '/', '-', '!' */
    static const qr_u8 g_num[10][5] = {
        {0x3E,0x51,0x49,0x45,0x3E}, {0x00,0x42,0x7F,0x40,0x00},
        {0x42,0x61,0x51,0x49,0x46}, {0x21,0x41,0x45,0x4B,0x31},
        {0x18,0x14,0x12,0x7F,0x10}, {0x27,0x45,0x45,0x45,0x39},
        {0x3C,0x4A,0x49,0x49,0x30}, {0x01,0x71,0x09,0x05,0x03},
        {0x36,0x49,0x49,0x49,0x36}, {0x06,0x49,0x49,0x29,0x1E},
    };
    static const qr_u8 g_alpha[26][5] = {
        {0x7E,0x11,0x11,0x11,0x7E}, {0x7F,0x49,0x49,0x49,0x36},
        {0x3E,0x41,0x41,0x41,0x22}, {0x7F,0x41,0x41,0x22,0x1C},
        {0x7F,0x49,0x49,0x49,0x41}, {0x7F,0x09,0x09,0x09,0x01},
        {0x3E,0x41,0x49,0x49,0x7A}, {0x7F,0x08,0x08,0x08,0x7F},
        {0x00,0x41,0x7F,0x41,0x00}, {0x20,0x40,0x41,0x3F,0x01},
        {0x7F,0x08,0x14,0x22,0x41}, {0x7F,0x40,0x40,0x40,0x40},
        {0x7F,0x02,0x0C,0x02,0x7F}, {0x7F,0x04,0x08,0x10,0x7F},
        {0x3E,0x41,0x41,0x41,0x3E}, {0x7F,0x09,0x09,0x09,0x06},
        {0x3E,0x41,0x51,0x21,0x5E}, {0x7F,0x09,0x19,0x29,0x46},
        {0x46,0x49,0x49,0x49,0x31}, {0x01,0x01,0x7F,0x01,0x01},
        {0x3F,0x40,0x40,0x40,0x3F}, {0x1F,0x20,0x40,0x20,0x1F},
        {0x3F,0x40,0x38,0x40,0x3F}, {0x63,0x14,0x08,0x14,0x63},
        {0x07,0x08,0x70,0x08,0x07}, {0x61,0x51,0x49,0x45,0x43},
    };
    if (ch >= '0' && ch <= '9') return g_num[(qr_u32)(ch - '0')][col];
    if (ch >= 'A' && ch <= 'Z') return g_alpha[(qr_u32)(ch - 'A')][col];
    if (ch == ':') return (col == 2u) ? 0x36u : 0u;
    if (ch == '.') return (col == 2u) ? 0x60u : 0u;
    if (ch == '-') return (col >= 1u && col <= 3u) ? 0x08u : 0u;
    if (ch == '/') { static const qr_u8 sl[5] = {0x20,0x10,0x08,0x04,0x02}; return sl[col]; }
    if (ch == '!') return (col == 2u) ? 0x5Fu : 0u;
    if (ch == '|') return (col == 2u) ? 0x7Fu : 0u;
    return 0u;
}

static inline void qrlb_osd_draw_str(void *dst_virt, qr_u32 bmp_w, qr_u32 bmp_h,
                                     qr_u32 rowpx, qr_u32 fmt,
                                     qr_u32 x0, qr_u32 y0, const char *s,
                                     qr_u16 px16, qr_u32 px32) {
    if (!dst_virt || !s) return;
    qr_u32 cx = x0;
    for (qr_u32 i = 0u; s[i] != '\0' && cx + 6u <= bmp_w; i++, cx += 6u) {
        for (qr_u32 col = 0u; col < 5u; col++) {
            qr_u8 bits = qrlb_font_col(s[i], col);
            for (qr_u32 row = 0u; row < 7u; row++) {
                if ((bits >> row) & 1u) {
                    qrlb_osd_fill_rect(dst_virt, bmp_w, bmp_h, rowpx, fmt, cx + col, y0 + row, 1u, 1u, px16, px32);
                }
            }
        }
    }
}

/*
 * Render a crisp, immediately phone-scannable QR card centered onto Sony's 640x480 OSD:
 *   - 4-module pure opaque white quiet zone (RGBA4444=0xFFFF, ABGR8888=0xFFFFFFFF)
 *   - Sharp opaque black QR modules (RGBA4444=0x000F, ABGR8888=0xFF000000)
 *   - Dark caption strip underneath with crisp white 5x7 text
 */
static inline qr_u32 qrlb_render_osd_qr(void *dst_virt, qr_u32 bmp_w, qr_u32 bmp_h,
                                        qr_u32 rowpx, qr_u32 fmt,
                                        const struct qrlb_matrix *m, const char *caption) {
    if (!dst_virt || !m || m->dim < 21u || m->dim > 29u) return 0u;
    if (bmp_w < 320u || bmp_h < 240u || (fmt != 1u && fmt != 2u)) return 0u;

    const qr_u16 W16 = 0xFFFFu;        /* Opaque White RGBA4444 */
    const qr_u16 K16 = 0x000Fu;        /* Opaque Black RGBA4444 */
    const qr_u16 B16 = 0x112Eu;        /* Dark Slate Caption BG */
    const qr_u32 W32 = 0xFFFFFFFFu;    /* Opaque White ABGR8888 */
    const qr_u32 K32 = 0xFF000000u;    /* Opaque Black ABGR8888 */
    const qr_u32 B32 = 0xEE221A14u;    /* Dark Slate Caption BG */

    qr_u32 dim = m->dim;
    qr_u32 quiet = 4u;
    qr_u32 total_mods = dim + quiet * 2u;
    /* Choose largest integer scale fitting comfortably within center 62% of OSD height */
    qr_u32 max_side = (bmp_h * 62u) / 100u;
    qr_u32 scale = max_side / total_mods;
    if (scale < 4u) scale = 4u;
    if (scale > 10u) scale = 10u;

    qr_u32 card_w = total_mods * scale;
    qr_u32 card_h = total_mods * scale;
    qr_u32 cap_h  = 18u;
    qr_u32 ox     = (bmp_w > card_w) ? ((bmp_w - card_w) / 2u) : 0u;
    qr_u32 oy     = (bmp_h > card_h + cap_h) ? ((bmp_h - card_h - cap_h) / 2u) : 0u;

    /* 2 px dark outer frame + pure white quiet zone */
    if (ox >= 2u && oy >= 2u) {
        qrlb_osd_fill_rect(dst_virt, bmp_w, bmp_h, rowpx, fmt, ox - 2u, oy - 2u, card_w + 4u, card_h + cap_h + 4u, K16, K32);
    }
    qrlb_osd_fill_rect(dst_virt, bmp_w, bmp_h, rowpx, fmt, ox, oy, card_w, card_h, W16, W32);

    /* Draw sharp black QR modules */
    qr_u32 qx = ox + quiet * scale;
    qr_u32 qy = oy + quiet * scale;
    for (qr_u32 r = 0u; r < dim; r++) {
        for (qr_u32 c = 0u; c < dim; c++) {
            if (m->mod[r * dim + c] != 0u) {
                qrlb_osd_fill_rect(dst_virt, bmp_w, bmp_h, rowpx, fmt,
                                   qx + c * scale, qy + r * scale, scale, scale, K16, K32);
            }
        }
    }

    /* Draw bottom caption bar */
    qrlb_osd_fill_rect(dst_virt, bmp_w, bmp_h, rowpx, fmt, ox, oy + card_h, card_w, cap_h, B16, B32);
    if (caption && caption[0] != '\0') {
        qr_u32 clen = qrlb_strlen(caption);
        qr_u32 tx_w = clen * 6u;
        qr_u32 tx   = (card_w > tx_w) ? (ox + (card_w - tx_w) / 2u) : (ox + 4u);
        qrlb_osd_draw_str(dst_virt, bmp_w, bmp_h, rowpx, fmt, tx, oy + card_h + 5u, caption, W16, W32);
    }
    return 1u;
}

#endif /* WAVE39_QR_LABS_CORE_H */
