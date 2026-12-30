/*
 * melanin_tone_core.h -- Pure Freestanding Integer Color Science Core for Wave 38:
 *                        Inclusive Skin-Tone / Melanin Cinema Lab (`melanin_tone_c2_v1`)
 * Target: Sony ILCE-7CM2 (a7C II, Firmware Ver. 2.01) -- ARMv8.0-A Cortex-A53
 *
 * 100% pure integer, freestanding C11:
 *   - ZERO floating-point instructions, ZERO FP/SIMD registers, ZERO libc, ZERO heap
 *   - ZERO ADRP, ZERO ARMv8.1 LSE, ZERO R_AARCH64_ABS64 / Section 1B internal ASCII ptrs
 *   - Grounded in real color science:
 *       * Monk Skin Tone Scale (MST 1-10) & CIE L*a*b* / ITA-angle melanin reflectance locus
 *       * Rec.709 & S-Log3 (41% 18%-gray) inclusive false color exposure bands
 *       * Bradford Young / Kodak Vision3 500T shadow-density & golden-amber specular sheen science
 *       * Anti-green/olive shadow-cast neutralizer for fluorescent/LED fixtures (Y < 0.35)
 *       * Mixed-complexion dynamic-range balancing (MST 1-3 + MST 8-10 simultaneous framing)
 *   - Generates calibrated 33^3 3D LUTs + exact 48,128 B (0xBC00) Sony BIONZ XR IPSX hardware MLUTs
 *   - Includes pure-integer LiveView PRC L1 Bank 1/2/3 parser & Spot Sheen + Shadow Meter (dEV)
 *
 * SPDX-License-Identifier: GPL-3.0-only
 */
#ifndef MELANIN_TONE_CORE_H
#define MELANIN_TONE_CORE_H

typedef unsigned char      mltn_u8;
typedef signed char        mltn_i8;
typedef unsigned short     mltn_u16;
typedef signed short       mltn_i16;
typedef unsigned int       mltn_u32;
typedef int                mltn_i32;
#ifndef HOST_TEST
typedef unsigned long      mltn_u64;
typedef long               mltn_i64;
#else
typedef unsigned long long mltn_u64;
typedef long long          mltn_i64;
#endif

/* Module Identity & Menu Layout (Exclusive Ver. 2.01 donor leaf 0x002A / 0x05AE2770) */
#define MLTN_MAGIC              0x4E544C4Du /* 'MLTN' */
#define MLTN_VERSION            1u
#define MLTN_NROWS              8u
#ifndef UX_SRC_MLTN
#define UX_SRC_MLTN             47u
#endif

/* 8 Menu Rows (aliases 200..207 @ 0x05ABE678..0x05ABEC37) */
#define MLTN_ROW_OFF            0u /* Off (restores stock volatile MLUT / stops spot meter) */
#define MLTN_ROW_FC_709         1u /* MST 1-10 False Color (Rec.709) */
#define MLTN_ROW_FC_SLOG3       2u /* MST 1-10 False Color (S-Log3) */
#define MLTN_ROW_LUT_500T       3u /* LUT: Melanin Luminous 500T */
#define MLTN_ROW_LUT_PORTRA     4u /* LUT: Deep Umber Portra */
#define MLTN_ROW_LUT_MIXED      5u /* LUT: Mixed-Tone Balanced */
#define MLTN_ROW_LUT_VELVET     6u /* LUT: Studio Velvet (No-Ash) */
#define MLTN_ROW_SPOT_METER     7u /* Sheen + Shadow Meter (Spot) */

#define MLTN_NLUTS              6u /* Rows 1..6 are hardware 3D MLUTs */
#define MLTN_CUBE_N             33u
#define MLTN_CUBE_NODES         (33u * 33u * 33u) /* 35,937 nodes */
#define MLTN_IPSX_BIN_SIZE      0xBC00u           /* 48,128 B exact Sony IPSX binary */
#define MLTN_IPSX_MMAP_SIZE     0xC000u           /* 49,152 B page-aligned volatile mmap */
#define MLTN_IPSX_SRAM_SIZE     0xBB80u           /* 48,000 B (3 x 8 x 1000 u16 Q13) */
#define MLTN_IPSX_REG_OFF       0xBB80u
#define MLTN_IPSX_REG_SIZE      0x007Cu           /* 124 B (31 u32) */
#define MLTN_DMM_POOL_ID        0x062Au
#define MLTN_HW_USER_SLOT       14u               /* Dedicated User LUT #15 (sel=17); leaves #16 for mlut_ram */

/* Error codes (dw[6]) */
#define MLTN_ERR_OK             0u
#define MLTN_ERR_BADARG         1u
#define MLTN_ERR_BADMODE        2u
#define MLTN_ERR_EMBED_GUARD    3u /* Embed LUT == ON blocked False Color upload */
#define MLTN_ERR_MMAP           4u
#define MLTN_ERR_DMM_ALLOC      5u
#define MLTN_ERR_DMM_COPY       6u
#define MLTN_ERR_IPC            7u
#define MLTN_ERR_PTHREAD        8u
#define MLTN_ERR_DMA            9u

/* MST Exposure Band Classification (for both False Color & Spot Meter) */
#define MLTN_BAND_CRUSH         0u /* Shadow Crush Risk */
#define MLTN_BAND_FLOOR         1u /* Melanin Floor Guard */
#define MLTN_BAND_MST8_10       2u /* MST 8-10 Deep Key */
#define MLTN_BAND_MST5_7        3u /* MST 5-7 Mid-Deep Key */
#define MLTN_BAND_SHEEN         4u /* Specular Sheen Zone */
#define MLTN_BAND_MST1_4        5u /* MST 1-4 Light Key */
#define MLTN_BAND_CONTEXT       6u /* Neutral Context (non-skin high midtones) */
#define MLTN_BAND_CLIP          7u /* Highlight Clip */

/* Fixed-point Q28 & Q30 constants (exact parity with Ver. 2.01 BIONZ XR IPSX math) */
#define MLTN_Q28_SHIFT          28
#define MLTN_Q28_ONE            (1LL << MLTN_Q28_SHIFT)      /* 268,435,456 */
#define MLTN_Q28_HALF           (1LL << (MLTN_Q28_SHIFT - 1))

#define MLTN_Q28_1023           274609471488LL
#define MLTN_Q28_SLOG3_CUT      45958913528LL  /* 171.2102946929 * 2^28 */
#define MLTN_Q28_SLOG3_420      112742891520LL /* 420.0 * 2^28 */
#define MLTN_Q28_SLOG3_95       25501368320LL  /* 95.0 * 2^28 */
#define MLTN_Q28_SLOG3_EXP      3410032LL      /* (log2(10) / 261.5) * 2^28 */
#define MLTN_Q28_SLOG3_LIN      39626LL        /* (0.01125 / 76.2102946929) * 2^28 */
#define MLTN_Q28_019            51002737LL     /* 0.19 * 2^28 */
#define MLTN_Q28_001            2684355LL      /* 0.01 * 2^28 */
#define MLTN_Q28_SQRT2          379625062LL    /* sqrt(2) * 2^28 */
#define MLTN_Q28_2_OV_LN2       774541002LL    /* (2 / ln(2)) * 2^28 */
#define MLTN_Q28_LN2            186065279LL    /* ln(2) * 2^28 */

#define MLTN_Q30_SHIFT          30
#define MLTN_Q30_ONE            (1LL << MLTN_Q30_SHIFT)      /* 1,073,741,824 */
#define MLTN_Q30_HALF           (1LL << (MLTN_Q30_SHIFT - 1))

/* Verified Ver. 2.01 Sony IPSX hardware register trailer (31 u32 = 0x7C B) */
static const mltn_u32 MLTN_IPSX_REG_WORDS[31] = {
    0x00000001u, 0x00000000u, 0x00000000u, 0x00000000u,
    0x00000000u, 0x00010101u, 0x00000000u, 0x00000000u,
    0x00000000u, 0x00000000u, 0x00000000u,
    0x000002F8u, 0x00000447u, 0x00000596u, 0x000006E4u,
    0x00000833u, 0x00000981u, 0x00000AD0u, 0x00000C1Fu,
    0x00000D6Du, 0x00000EBCu, 0x0000100Bu, 0x00001159u,
    0x000012A8u, 0x000013F7u, 0x00001545u, 0x00001694u,
    0x000017E2u, 0x00001931u, 0x00001A80u, 0x00001BCEu,
};

/* Exact Ver. 2.01 Sony IPSX 20-point S-Log3 lattice knots in Q28 (0.092864..0.868998) */
static const mltn_i32 MLTN_IPSX_KNOTS_Q28[20] = {
    24928024,  35893388,  46858752,  57824112,  68789480,
    79754840,  90720200, 101685568, 112650928, 123616296,
   134581664, 145547024, 156512384, 167477744, 178443104,
   189408480, 200373840, 211339200, 222304576, 233269920,
};

/* Precomputed Sony IPSX 20-point grid indices & Q30 fractions for 33^3 LUT compilation */
static const mltn_u8 MLTN_CUBE33_I0[20] = {
    2, 4, 5, 6, 8, 9, 10, 12, 13, 14, 16, 17, 18, 19, 21, 22, 23, 25, 26, 27
};
static const mltn_u8 MLTN_CUBE33_I1[20] = {
    3, 5, 6, 7, 9, 10, 11, 13, 14, 15, 17, 18, 19, 20, 22, 23, 24, 26, 27, 28
};
static const mltn_i32 MLTN_CUBE33_FQ30[20] = {
   1043303424,  299386368,  629211136,  959035392,  215118848,
    544943104,  874767360,  130850816,  460675072,  790500352,
     46583808,  376408064,  706232320, 1036056576,  292139008,
    621965312,  951789568,  207872000,  537698304,  867520512,
};

/* =========================================================================
 * 1. Pure Freestanding Byte, String & Fixed-Point Q28 Math (0 FP, 0 libc!)
 * ========================================================================= */

static inline void mltn_zero(void *dst, mltn_u32 n) {
    mltn_u8 *p = (mltn_u8 *)dst;
    for (mltn_u32 i = 0u; i < n; i++) p[i] = 0u;
}

static inline void mltn_copy(void *dst, const void *src, mltn_u32 n) {
    mltn_u8 *d = (mltn_u8 *)dst;
    const mltn_u8 *s = (const mltn_u8 *)src;
    for (mltn_u32 i = 0u; i < n; i++) d[i] = s[i];
}

static inline void mltn_put_le16(mltn_u8 *p, mltn_u16 v) {
    p[0] = (mltn_u8)(v & 0xFFu);
    p[1] = (mltn_u8)((v >> 8u) & 0xFFu);
}

static inline void mltn_put_le32(mltn_u8 *p, mltn_u32 v) {
    p[0] = (mltn_u8)(v & 0xFFu);
    p[1] = (mltn_u8)((v >> 8u) & 0xFFu);
    p[2] = (mltn_u8)((v >> 16u) & 0xFFu);
    p[3] = (mltn_u8)((v >> 24u) & 0xFFu);
}

static inline mltn_u32 mltn_le16(const mltn_u8 *p) {
    return (mltn_u32)p[0] | ((mltn_u32)p[1] << 8u);
}

static inline mltn_u32 mltn_le32(const mltn_u8 *p) {
    return (mltn_u32)p[0] | ((mltn_u32)p[1] << 8u) |
           ((mltn_u32)p[2] << 16u) | ((mltn_u32)p[3] << 24u);
}

static inline mltn_u64 mltn_le64(const mltn_u8 *p) {
    return (mltn_u64)mltn_le32(p) | ((mltn_u64)mltn_le32(p + 4u) << 32u);
}

static inline const char *mltn_zstr_nth(const char *pool, mltn_u32 idx) {
    const char *p = pool;
    for (mltn_u32 i = 0u; i < idx; i++) {
        while (*p) p++;
        p++;
    }
    return p;
}

static inline mltn_u32 mltn_append_str(char *dst, mltn_u32 pos, mltn_u32 cap, const char *s) {
    if (!dst || !s || cap == 0u) return pos;
    while (*s && pos + 1u < cap) dst[pos++] = *s++;
    dst[pos] = '\0';
    return pos;
}

static inline mltn_u32 mltn_append_u32(char *dst, mltn_u32 pos, mltn_u32 cap, mltn_u32 v) {
    char tmp[12];
    mltn_u32 n = 0u;
    if (!dst || cap == 0u) return pos;
    do {
        tmp[n++] = (char)('0' + (v % 10u));
        v /= 10u;
    } while (v != 0u && n < 12u);
    while (n > 0u && pos + 1u < cap) dst[pos++] = tmp[--n];
    dst[pos] = '\0';
    return pos;
}

static inline mltn_i64 mltn_q28_clamp01(mltn_i64 v) {
    if (v < 0LL) return 0LL;
    if (v > MLTN_Q28_ONE) return MLTN_Q28_ONE;
    return v;
}

static inline mltn_i64 mltn_q28_u8(mltn_u8 c) {
    return (((mltn_i64)c << MLTN_Q28_SHIFT) + 127LL) / 255LL;
}

/* Native 64x64->128 multiply (AArch64 MUL + SMULH, 0 libgcc, 0 FP!) */
static inline mltn_i64 mltn_q28_mul(mltn_i64 a, mltn_i64 b) {
    __int128 p = (__int128)a * (__int128)b;
    if (p >= 0) return (mltn_i64)((p + (__int128)MLTN_Q28_HALF) >> MLTN_Q28_SHIFT);
    return -(mltn_i64)(((-p) + (__int128)MLTN_Q28_HALF) >> MLTN_Q28_SHIFT);
}

static inline mltn_i64 mltn_q28_div(mltn_i64 a, mltn_i64 b) {
    if (b == 0LL) return 0LL;
    int neg = ((a < 0LL) ^ (b < 0LL));
    mltn_u64 na = (a < 0LL) ? (mltn_u64)(-a) : (mltn_u64)a;
    mltn_u64 nb = (b < 0LL) ? (mltn_u64)(-b) : (mltn_u64)b;
    int sh = MLTN_Q28_SHIFT;
    while (sh > 0 && na >= (1ULL << (62 - sh))) {
        nb >>= 1u;
        sh--;
    }
    if (nb == 0ULL) return neg ? (-16LL * MLTN_Q28_ONE) : (16LL * MLTN_Q28_ONE);
    mltn_u64 v = ((na << (mltn_u32)sh) + (nb >> 1u)) / nb;
    return neg ? -(mltn_i64)v : (mltn_i64)v;
}

static inline mltn_i64 mltn_q28_log2(mltn_i64 x) {
    if (x <= 0LL) return -100LL * MLTN_Q28_ONE;
    mltn_u64 ux = (mltn_u64)x;
    int k = 63 - __builtin_clzll(ux);
    mltn_i64 exp = (mltn_i64)(k - MLTN_Q28_SHIFT);
    mltn_i64 m = (k >= MLTN_Q28_SHIFT) ? (mltn_i64)(ux >> (mltn_u32)(k - MLTN_Q28_SHIFT))
                                       : (mltn_i64)(ux << (mltn_u32)(MLTN_Q28_SHIFT - k));
    if (m >= MLTN_Q28_SQRT2) {
        m >>= 1;
        exp += 1LL;
    }
    mltn_i64 t  = mltn_q28_div(m - MLTN_Q28_ONE, m + MLTN_Q28_ONE);
    mltn_i64 t2 = mltn_q28_mul(t, t);
    mltn_i64 poly = mltn_q28_mul(38347923LL, t2) + 53687091LL;
    poly          = mltn_q28_mul(poly, t2)       + 89478485LL;
    poly          = mltn_q28_mul(poly, t2)       + MLTN_Q28_ONE;
    mltn_i64 l2m  = mltn_q28_mul(MLTN_Q28_2_OV_LN2, mltn_q28_mul(t, poly));
    return (exp << MLTN_Q28_SHIFT) + l2m;
}

static inline mltn_i64 mltn_q28_exp2(mltn_i64 x) {
    if (x < -28LL * MLTN_Q28_ONE) return 0LL;
    if (x >  14LL * MLTN_Q28_ONE) x = 14LL * MLTN_Q28_ONE;
    mltn_i64 k = (x >= 0LL) ? ((x + MLTN_Q28_HALF) >> MLTN_Q28_SHIFT)
                            : -(((-x) + MLTN_Q28_HALF) >> MLTN_Q28_SHIFT);
    mltn_i64 f = x - (k << MLTN_Q28_SHIFT);
    mltn_i64 u = mltn_q28_mul(f, MLTN_Q28_LN2);
    mltn_i64 p = mltn_q28_mul(u, 372827LL)   + 2236962LL;
    p          = mltn_q28_mul(p, u)          + 11184811LL;
    p          = mltn_q28_mul(p, u)          + 44739243LL;
    p          = mltn_q28_mul(p, u)          + 134217728LL;
    p          = mltn_q28_mul(p, u)          + MLTN_Q28_ONE;
    p          = mltn_q28_mul(p, u)          + MLTN_Q28_ONE;
    if (k >= 0LL) return p << (mltn_u32)k;
    mltn_i64 s = -k;
    if (s > 34LL) return 0LL;
    return (p + (1LL << (mltn_u32)(s - 1LL))) >> (mltn_u32)s;
}

static inline mltn_i64 mltn_q28_pow(mltn_i64 base, mltn_i64 exp_q28) {
    if (base <= 0LL) return 0LL;
    return mltn_q28_exp2(mltn_q28_mul(exp_q28, mltn_q28_log2(base)));
}

/* Official Sony S-Log3 EOTF (Q28) */
static inline mltn_i64 mltn_slog3_to_lin_q28(mltn_i64 x) {
    mltn_i64 c = mltn_q28_mul(x, MLTN_Q28_1023);
    if (c >= MLTN_Q28_SLOG3_CUT) {
        mltn_i64 e = mltn_q28_mul(c - MLTN_Q28_SLOG3_420, MLTN_Q28_SLOG3_EXP);
        mltn_i64 v = mltn_q28_mul(mltn_q28_exp2(e), MLTN_Q28_019) - MLTN_Q28_001;
        return (v > 0LL) ? v : 0LL;
    }
    mltn_i64 v = mltn_q28_mul(c - MLTN_Q28_SLOG3_95, MLTN_Q28_SLOG3_LIN);
    return (v > 0LL) ? v : 0LL;
}

/* Published Sony S-Gamut3.Cine -> Linear Rec.709 matrix + AMPAS C1 gamut compression (Q28) */
static inline void mltn_sg3c_to_709_soft_q28(mltn_i64 r, mltn_i64 g, mltn_i64 b,
                                             mltn_i64 *or_, mltn_i64 *og, mltn_i64 *ob) {
    mltn_i64 r7 = mltn_q28_mul(436730352LL, r) + mltn_q28_mul(-144992329LL, g) + mltn_q28_mul(-23302586LL, b);
    mltn_i64 g7 = mltn_q28_mul(-47919890LL, r) + mltn_q28_mul( 380625617LL, g) + mltn_q28_mul(-64270266LL, b);
    mltn_i64 b7 = mltn_q28_mul(-11928226LL, r) + mltn_q28_mul( -52591874LL, g) + mltn_q28_mul(332955556LL, b);
    mltn_i64 m = r7;
    if (g7 > m) m = g7;
    if (b7 > m) m = b7;
    if (m <= 268LL) { *or_ = 0LL; *og = 0LL; *ob = 0LL; return; }
    const mltn_i64 th  = 228170138LL; /* 0.85 */
    const mltn_i64 lim =  40265318LL; /* 0.15 */
    mltn_i64 ch[3] = { r7, g7, b7 };
    for (mltn_u32 i = 0u; i < 3u; i++) {
        mltn_i64 d = mltn_q28_div(m - ch[i], m);
        if (d > th) {
            mltn_i64 e = d - th;
            d = th + mltn_q28_div(mltn_q28_mul(lim, e), lim + e);
        }
        mltn_i64 v = mltn_q28_mul(m, MLTN_Q28_ONE - d);
        ch[i] = (v < 0LL) ? 0LL : v;
    }
    *or_ = ch[0]; *og = ch[1]; *ob = ch[2];
}

/* ITU-R BT.709 Display OETF (Q28) */
static inline mltn_i64 mltn_bt709_oetf_q28(mltn_i64 v) {
    v = mltn_q28_clamp01(v);
    if (v < 4831838LL) return mltn_q28_mul(1207959552LL, v); /* 4.5 * v */
    return mltn_q28_clamp01(mltn_q28_mul(295010566LL, mltn_q28_pow(v, 120795955LL)) - 26575110LL);
}

/* =========================================================================
 * 2. Inclusive Monk Skin Tone (MST 1-10) False Color Bands (Rec.709 & S-Log3)
 * ========================================================================= */

/* Band palette RGB8 (pure .rodata, ZERO pointers!) */
static const mltn_u8 MLTN_BAND_RGB8[8][3] = {
    { 0x5Bu, 0x0Au, 0x91u }, /* 0: MLTN_BAND_CRUSH   -- Deep Violet     (SHADOW CRUSH RISK) */
    { 0x2Du, 0x2Au, 0xC8u }, /* 1: MLTN_BAND_FLOOR   -- Indigo          (MELANIN FLOOR GUARD) */
    { 0xC8u, 0x78u, 0x28u }, /* 2: MLTN_BAND_MST8_10 -- Rich Amber/Brz  (MST 8-10 DEEP KEY) */
    { 0xEAu, 0xB8u, 0x30u }, /* 3: MLTN_BAND_MST5_7  -- Warm Gold       (MST 5-7 MID-DEEP KEY) */
    { 0xF2u, 0xA2u, 0xB8u }, /* 4: MLTN_BAND_SHEEN   -- Champagne/Pink  (SPECULAR SHEEN ZONE) */
    { 0xFFu, 0xD4u, 0xA8u }, /* 5: MLTN_BAND_MST1_4  -- Pale Peach      (MST 1-4 LIGHT KEY) */
    { 0x80u, 0x80u, 0x80u }, /* 6: MLTN_BAND_CONTEXT -- Neutral Gray    (replaced by live Y) */
    { 0xE8u, 0x18u, 0x28u }, /* 7: MLTN_BAND_CLIP    -- Crimson         (HIGHLIGHT CLIP) */
};

/* Classify Rec.709 IRE (0..1000 in tenths of IRE) into exact MST 1-10 inclusive exposure band */
static inline mltn_u32 mltn_classify_mst_709_ire10(mltn_u32 ire10) {
    if (ire10 < 180u)  return MLTN_BAND_CRUSH;
    if (ire10 < 220u)  return MLTN_BAND_FLOOR;
    if (ire10 < 380u)  return MLTN_BAND_MST8_10;
    if (ire10 < 500u)  return MLTN_BAND_MST5_7;
    if (ire10 < 640u)  return MLTN_BAND_SHEEN;
    if (ire10 < 740u)  return MLTN_BAND_MST1_4;
    if (ire10 <= 940u) return MLTN_BAND_CONTEXT;
    return MLTN_BAND_CLIP;
}

/* Classify S-Log3 signal IRE (0..1000 in tenths of %) into exact S-Log3 MST 1-10 band */
static inline mltn_u32 mltn_classify_mst_slog3_ire10(mltn_u32 ire10) {
    if (ire10 < 240u)  return MLTN_BAND_CRUSH;
    if (ire10 < 280u)  return MLTN_BAND_FLOOR;
    if (ire10 < 400u)  return MLTN_BAND_MST8_10;
    if (ire10 < 480u)  return MLTN_BAND_MST5_7;
    if (ire10 < 550u)  return MLTN_BAND_SHEEN;
    if (ire10 < 620u)  return MLTN_BAND_MST1_4;
    if (ire10 <= 900u) return MLTN_BAND_CONTEXT;
    return MLTN_BAND_CLIP;
}

/* =========================================================================
 * 3. Melanin Cinema Grade Presets (Rows 3..6) -- Pure Integer Q28 Math
 * ========================================================================= */

struct mltn_grade_spec {
    mltn_i32 exp_gain;        /* Linear exposure trim (Q28, 1.0 = 268435456) */
    mltn_i32 toe_slope;       /* Shadow separation slope (Q28; >1.0 lifts deep skin detail, 0 black lift!) */
    mltn_i32 sh_power;        /* Filmic highlight shoulder exponent (Q28, e.g. 1.40..1.75) */
    mltn_i32 sh_inv_power;    /* 1 / sh_power (Q28) */
    mltn_i32 green_suppress;  /* Anti-green/olive shadow neutralizer strength for Y < 0.35 (Q28) */
    mltn_i32 sheen_amber;     /* Golden-amber specular cheekbone roll-off strength for Y > 0.50 (Q28) */
    mltn_i32 mixed_lift;      /* Mixed-tone deep shadow rescue (0.04..0.28) without ash (Q28) */
    mltn_i32 mixed_shoulder;  /* Mixed-tone early fair-skin shoulder compression (Q28) */
    mltn_i32 sat_scale;       /* Chroma saturation scale (Q28) */
    mltn_i32 warm_r;          /* Linear warm undertone R gain (Q28) */
    mltn_i32 warm_g;          /* Linear warm undertone G gain (Q28) */
    mltn_i32 warm_b;          /* Linear warm undertone B gain (Q28) */
    mltn_i32 umber_hue_pull;  /* Deep-skin mahogany/umber hue preservation pull toward 18-32 deg (Q28) */
};

/* Flat pure-.rodata specification table for Rows 3..6 (ZERO pointers!) */
static const struct mltn_grade_spec MLTN_GRADE_SPECS[4] = {
    { /* [0] Row 3: Melanin Luminous 500T (Vision3 500T / Bradford Young science) */
        273804165,  /* exp_gain       = 1.02 */
        287225938,  /* toe_slope      = 1.07 */
        402653184,  /* sh_power       = 1.50 */
        178956971,  /* sh_inv_power   = 0.667 */
        228170138,  /* green_suppress = 0.85 */
        174483046,  /* sheen_amber    = 0.65 */
         40265318,  /* mixed_lift     = 0.15 */
         40265318,  /* mixed_shoulder = 0.15 */
        276488520,  /* sat_scale      = 1.03 */
        277830697,  /* warm_r         = 1.035 */
        263066747,  /* warm_g         = 0.980 */
        255013683,  /* warm_b         = 0.950 */
        107374182,  /* umber_hue_pull = 0.40 */
    },
    { /* [1] Row 4: Deep Umber Portra (Warm sunlit MST 6-10 portrait separation) */
        295279002,  /* exp_gain       = 1.10 */
        300647711,  /* toe_slope      = 1.12 */
        389231411,  /* sh_power       = 1.45 */
        185127901,  /* sh_inv_power   = 0.690 */
        187904819,  /* green_suppress = 0.70 */
        120795955,  /* sheen_amber    = 0.45 */
         67108864,  /* mixed_lift     = 0.25 */
         40265318,  /* mixed_shoulder = 0.15 */
        273804165,  /* sat_scale      = 1.02 */
        281857229,  /* warm_r         = 1.050 */
        264408924,  /* warm_g         = 0.985 */
        252329329,  /* warm_b         = 0.940 */
         93952410,  /* umber_hue_pull = 0.35 */
    },
    { /* [2] Row 5: Mixed-Tone Balanced (MST 1-3 + MST 8-10 simultaneous DR balance) */
        268435456,  /* exp_gain       = 1.00 */
        316753838,  /* toe_slope      = 1.18 */
        343597384,  /* sh_power       = 1.28 */
        209715200,  /* sh_inv_power   = 0.781 */
        174483046,  /* green_suppress = 0.65 */
         93952410,  /* sheen_amber    = 0.35 */
        174483046,  /* mixed_lift     = 0.65 */
        161061274,  /* mixed_shoulder = 0.60 */
        265751101,  /* sat_scale      = 0.99 */
        273804165,  /* warm_r         = 1.020 */
        263066747,  /* warm_g         = 0.980 */
        260382392,  /* warm_b         = 0.970 */
         67108864,  /* umber_hue_pull = 0.25 */
    },
    { /* [3] Row 6: Studio Velvet (No-Ash) (Deep studio shadows, zero gray/green chalk) */
        273804165,  /* exp_gain       = 1.02 */
        257698038,  /* toe_slope      = 0.96 */
        469762048,  /* sh_power       = 1.75 */
        153391689,  /* sh_inv_power   = 0.571 */
        241591910,  /* green_suppress = 0.90 */
        147639501,  /* sheen_amber    = 0.55 */
                0,  /* mixed_lift     = 0.00 */
         26843546,  /* mixed_shoulder = 0.10 */
        279172874,  /* sat_scale      = 1.04 */
        275146342,  /* warm_r         = 1.025 */
        260382392,  /* warm_g         = 0.970 */
        261724570,  /* warm_b         = 0.975 */
        120795955,  /* umber_hue_pull = 0.45 */
    },
};

/* Compute smooth pure-integer melanin skin-locus weight w_skin in [0..Q28_ONE]. */
static inline mltn_i64 mltn_skin_locus_weight_q28(mltn_i64 r, mltn_i64 g, mltn_i64 b) {
    if (r <= b + 536871LL) return 0LL;
    if (g < b) return 0LL;
    mltn_i64 rg = r - g;
    mltn_i64 rb = r - b;
    mltn_i64 ratio_rg = mltn_q28_div(rg, rb + 2684355LL);
    mltn_i64 w_hue;
    if (ratio_rg < -13421773LL || ratio_rg > 228170138LL) return 0LL;
    if (ratio_rg < 67108864LL) {
        w_hue = mltn_q28_clamp01(mltn_q28_div(ratio_rg + 13421773LL, 80530637LL));
    } else if (ratio_rg <= 161061274LL) {
        w_hue = MLTN_Q28_ONE;
    } else {
        w_hue = mltn_q28_clamp01(mltn_q28_div(228170138LL - ratio_rg, 67108864LL));
    }
    mltn_i64 chroma = mltn_q28_div(rb, r + 10737418LL);
    if (chroma <= 16106127LL) return 0LL;
    mltn_i64 w_chr = mltn_q28_clamp01(mltn_q28_div(chroma - 16106127LL, 53687091LL));
    return mltn_q28_mul(w_hue, w_chr);
}

/* Pure Fixed-Point Q28 Evaluator for ALL 6 Melanin Lab Hardware 3D LUTs (modes 1..6)! */
static inline void mltn_eval_lut_q28(mltn_u32 mode, mltn_i64 r, mltn_i64 g, mltn_i64 b,
                                     mltn_i64 out_rgb[3]) {
    r = mltn_q28_clamp01(r);
    g = mltn_q28_clamp01(g);
    b = mltn_q28_clamp01(b);

    if (mode == MLTN_ROW_FC_709 || mode == MLTN_ROW_FC_SLOG3) {
        mltn_i64 y = mltn_q28_clamp01(
            mltn_q28_mul(57069378LL, r) +
            mltn_q28_mul(191985038LL, g) +
            mltn_q28_mul(19381040LL, b));
        mltn_u32 ire10 = (mltn_u32)(((mltn_u64)y * 1000ULL + (mltn_u64)MLTN_Q28_HALF) >> MLTN_Q28_SHIFT);
        mltn_u32 band = (mode == MLTN_ROW_FC_709) ? mltn_classify_mst_709_ire10(ire10)
                                                  : mltn_classify_mst_slog3_ire10(ire10);
        if (band == MLTN_BAND_CONTEXT) {
            out_rgb[0] = y; out_rgb[1] = y; out_rgb[2] = y;
        } else {
            out_rgb[0] = mltn_q28_u8(MLTN_BAND_RGB8[band][0]);
            out_rgb[1] = mltn_q28_u8(MLTN_BAND_RGB8[band][1]);
            out_rgb[2] = mltn_q28_u8(MLTN_BAND_RGB8[band][2]);
        }
        return;
    }

    if (mode < MLTN_ROW_LUT_500T || mode > MLTN_ROW_LUT_VELVET) {
        out_rgb[0] = r; out_rgb[1] = g; out_rgb[2] = b;
        return;
    }

    const struct mltn_grade_spec *sp = &MLTN_GRADE_SPECS[mode - MLTN_ROW_LUT_500T];

    /* 1. S-Log3 -> Scene Linear -> S-Gamut3.Cine to Linear Rec.709 (with C1 gamut compression) */
    mltn_i64 rl = mltn_slog3_to_lin_q28(r);
    mltn_i64 gl = mltn_slog3_to_lin_q28(g);
    mltn_i64 bl = mltn_slog3_to_lin_q28(b);

    mltn_i64 r7 = 0LL, g7 = 0LL, b7 = 0LL;
    mltn_sg3c_to_709_soft_q28(rl, gl, bl, &r7, &g7, &b7);

    /* 2. Exposure trim + optical warm-undertone linear balance */
    r7 = mltn_q28_mul(mltn_q28_mul(r7, (mltn_i64)sp->exp_gain), (mltn_i64)sp->warm_r);
    g7 = mltn_q28_mul(mltn_q28_mul(g7, (mltn_i64)sp->exp_gain), (mltn_i64)sp->warm_g);
    b7 = mltn_q28_mul(mltn_q28_mul(b7, (mltn_i64)sp->exp_gain), (mltn_i64)sp->warm_b);

    /* 3. Scene-referred filmic luminance mapping (monotonic, zero black ash, soft highlight roll-off) */
    mltn_i64 y_lin = mltn_q28_mul(57079847LL, r7) + mltn_q28_mul(191976717LL, g7) + mltn_q28_mul(19378892LL, b7);
    if (y_lin <= 27LL) {
        out_rgb[0] = 0LL; out_rgb[1] = 0LL; out_rgb[2] = 0LL;
        return;
    }

    mltn_i64 yp   = mltn_q28_pow(y_lin, (mltn_i64)sp->sh_power);
    mltn_i64 den  = mltn_q28_pow(MLTN_Q28_ONE + yp, (mltn_i64)sp->sh_inv_power);
    mltn_i64 y_tm = mltn_q28_clamp01(mltn_q28_div(y_lin, den));
    mltn_i64 sc   = mltn_q28_div(y_tm, y_lin);

    mltn_i64 rs = mltn_q28_mul(r7, sc);
    mltn_i64 gs = mltn_q28_mul(g7, sc);
    mltn_i64 bs = mltn_q28_mul(b7, sc);

    mltn_i64 m_out = rs;
    if (gs > m_out) m_out = gs;
    if (bs > m_out) m_out = bs;
    mltn_i64 ds = mltn_q28_clamp01(mltn_q28_mul(y_tm - 171798692LL, 745654044LL));
    ds = mltn_q28_mul(mltn_q28_mul(ds, ds), 120795955LL);
    /* Soft photochemical highlight chroma ceiling: approaches 1.0 smoothly as y_tm -> 1.0 (zero harsh R-channel clip!) */
    mltn_i64 ch_ceil = y_tm + mltn_q28_mul(MLTN_Q28_ONE - y_tm, 187904819LL); /* y_tm + 0.70*(1 - y_tm) */
    if (m_out > ch_ceil && m_out > y_tm + 1024LL) {
        mltn_i64 req = mltn_q28_clamp01(mltn_q28_div(m_out - ch_ceil, m_out - y_tm));
        if (req > ds) ds = req;
    }
    mltn_i64 om = MLTN_Q28_ONE - ds;
    mltn_i64 pr = mltn_bt709_oetf_q28(mltn_q28_mul(rs, om) + mltn_q28_mul(y_tm, ds));
    mltn_i64 pg = mltn_bt709_oetf_q28(mltn_q28_mul(gs, om) + mltn_q28_mul(y_tm, ds));
    mltn_i64 pb = mltn_bt709_oetf_q28(mltn_q28_mul(bs, om) + mltn_q28_mul(y_tm, ds));

    /* 4. Perceptual Display-Space Melanin Shaping */
    mltn_i64 y_disp = mltn_q28_clamp01(
        mltn_q28_mul(57069378LL, pr) +
        mltn_q28_mul(191985038LL, pg) +
        mltn_q28_mul(19381040LL, pb));

    mltn_i64 y_new = y_disp;
    if (y_disp > 0LL && y_disp < MLTN_Q28_ONE) {
        mltn_i64 toe_env = mltn_q28_mul(y_disp, MLTN_Q28_ONE - y_disp);
        toe_env = mltn_q28_mul(toe_env, MLTN_Q28_ONE - y_disp);
        y_new += mltn_q28_mul((mltn_i64)sp->toe_slope - MLTN_Q28_ONE, toe_env);

        if (sp->mixed_lift > 0) {
            mltn_i64 sh_bell = mltn_q28_mul(y_disp, mltn_q28_mul(MLTN_Q28_ONE - y_disp, MLTN_Q28_ONE - y_disp));
            y_new += mltn_q28_mul((mltn_i64)sp->mixed_lift, mltn_q28_mul(sh_bell, 67108864LL));
        }
        if (sp->mixed_shoulder > 0 && y_disp > 139586437LL) {
            mltn_i64 hi_ex = mltn_q28_div(y_disp - 139586437LL, MLTN_Q28_ONE - 139586437LL);
            mltn_i64 hi_bell = mltn_q28_mul(hi_ex, MLTN_Q28_ONE - hi_ex);
            y_new -= mltn_q28_mul((mltn_i64)sp->mixed_shoulder, mltn_q28_mul(hi_bell, 64424509LL));
        }
        y_new = mltn_q28_clamp01(y_new);
    }

    mltn_i64 dy_scale = (y_disp > 268435LL) ? mltn_q28_div(y_new, y_disp) : MLTN_Q28_ONE;
    if (dy_scale > 375809638LL) dy_scale = 375809638LL;
    if (dy_scale < 187904819LL) dy_scale = 187904819LL;
    pr = mltn_q28_clamp01(mltn_q28_mul(pr, dy_scale));
    pg = mltn_q28_clamp01(mltn_q28_mul(pg, dy_scale));
    pb = mltn_q28_clamp01(mltn_q28_mul(pb, dy_scale));

    mltn_i64 y_cur = mltn_q28_clamp01(
        mltn_q28_mul(57069378LL, pr) +
        mltn_q28_mul(191985038LL, pg) +
        mltn_q28_mul(19381040LL, pb));
    pr = mltn_q28_clamp01(y_cur + mltn_q28_mul(pr - y_cur, (mltn_i64)sp->sat_scale));
    pg = mltn_q28_clamp01(y_cur + mltn_q28_mul(pg - y_cur, (mltn_i64)sp->sat_scale));
    pb = mltn_q28_clamp01(y_cur + mltn_q28_mul(pb - y_cur, (mltn_i64)sp->sat_scale));

    /* 4c. Anti-Green/Olive Shadow Cast Neutralizer (Full strength 0.04..0.35, taper to 0.54, zero black shift!) */
    if (sp->green_suppress > 0 && y_cur > 2684355LL && y_cur < 144955146LL) {
        mltn_i64 sh_w = (y_cur <= 93952410LL)
                      ? MLTN_Q28_ONE
                      : mltn_q28_clamp01(mltn_q28_div(144955146LL - y_cur, 51002737LL));
        mltn_i64 blk_fade = mltn_q28_clamp01(mltn_q28_div(y_cur - 2684355LL, 8053064LL));
        sh_w = mltn_q28_mul(sh_w, blk_fade);

        mltn_i64 g_ref = mltn_q28_mul(144955146LL, pr) + mltn_q28_mul(123480310LL, pb);
        mltn_i64 g_exc = pg - g_ref;
        if (g_exc > 0LL && pr >= mltn_q28_mul(228170138LL, pb)) {
            mltn_i64 w_warm = mltn_q28_clamp01(mltn_q28_div(pr - pb + 26843546LL, 67108864LL));
            mltn_i64 pull = mltn_q28_mul(mltn_q28_mul(g_exc, (mltn_i64)sp->green_suppress),
                                         mltn_q28_mul(sh_w, w_warm));
            mltn_i64 dg = mltn_q28_mul(pull, 161061274LL);
            pg = mltn_q28_clamp01(pg - dg);
            pr = mltn_q28_clamp01(pr + mltn_q28_mul(dg, 147639501LL));
            pb = mltn_q28_clamp01(pb - mltn_q28_mul(dg,  26843546LL));
        }
    }

    /* 4d. Deep-Melanin Umber Hue Preservation + Headroom-Safe Golden-Amber Specular Sheen Roll-Off */
    mltn_i64 w_skin = mltn_skin_locus_weight_q28(pr, pg, pb);
    if (w_skin > 0LL) {
        if (sp->umber_hue_pull > 0 && y_cur > 10737418LL && y_cur < 144955146LL) {
            mltn_i64 um_w = mltn_q28_mul(w_skin, mltn_q28_clamp01(mltn_q28_div(144955146LL - y_cur, 120795955LL)));
            mltn_i64 shift = mltn_q28_mul(mltn_q28_mul(um_w, (mltn_i64)sp->umber_hue_pull), 10737418LL);
            pr = mltn_q28_clamp01(pr + shift);
            pg = mltn_q28_clamp01(pg - mltn_q28_mul(shift,  80530637LL));
            pb = mltn_q28_clamp01(pb - mltn_q28_mul(shift, 161061274LL));
        }
        if (sp->sheen_amber > 0 && y_cur > 128849019LL && y_cur < MLTN_Q28_ONE) {
            mltn_i64 t_hi = mltn_q28_div(y_cur - 128849019LL, MLTN_Q28_ONE - 128849019LL);
            mltn_i64 sheen_bell = mltn_q28_mul(t_hi, MLTN_Q28_ONE - t_hi);
            mltn_i64 sh_amt = mltn_q28_mul(mltn_q28_mul(w_skin, sheen_bell), (mltn_i64)sp->sheen_amber);
            mltn_i64 warm_k = mltn_q28_mul(sh_amt, 40265318LL);
            /* Soft-asymptotic red/green headroom preserves warm golden-amber specular sheen without clipping! */
            pr = mltn_q28_clamp01(pr + mltn_q28_mul(warm_k, MLTN_Q28_ONE - pr));
            pg = mltn_q28_clamp01(pg + mltn_q28_mul(mltn_q28_mul(warm_k, 107374182LL), MLTN_Q28_ONE - pg));
            pb = mltn_q28_clamp01(pb - mltn_q28_mul(warm_k, 161061274LL));
        }
    }

    out_rgb[0] = pr;
    out_rgb[1] = pg;
    out_rgb[2] = pb;
}

/* =========================================================================
 * 4. 33^3 3D LUT Synthesizer & Sony BIONZ XR IPSX 48,128 B Compiler (0 FP!)
 * ========================================================================= */

static inline mltn_i64 mltn_tetra_q30(
    mltn_i64 fx, mltn_i64 fy, mltn_i64 fz,
    mltn_i64 c000, mltn_i64 c001, mltn_i64 c010, mltn_i64 c011,
    mltn_i64 c100, mltn_i64 c101, mltn_i64 c110, mltn_i64 c111)
{
    __int128 t;
    if (fx >= fy && fy >= fz) {
        t = (__int128)(MLTN_Q30_ONE - fx) * c000 + (__int128)(fx - fy) * c100
          + (__int128)(fy - fz) * c110 + (__int128)fz * c111;
    } else if (fx >= fz && fy < fz) {
        t = (__int128)(MLTN_Q30_ONE - fx) * c000 + (__int128)(fx - fz) * c100
          + (__int128)(fz - fy) * c101 + (__int128)fy * c111;
    } else if (fx < fy && fx > fz) {
        t = (__int128)(MLTN_Q30_ONE - fy) * c000 + (__int128)(fy - fx) * c010
          + (__int128)(fx - fz) * c110 + (__int128)fz * c111;
    } else if (fy > fz && fx <= fz) {
        t = (__int128)(MLTN_Q30_ONE - fy) * c000 + (__int128)(fy - fz) * c010
          + (__int128)(fz - fx) * c011 + (__int128)fx * c111;
    } else if (fx < fz && fx >= fy) {
        t = (__int128)(MLTN_Q30_ONE - fz) * c000 + (__int128)(fz - fx) * c001
          + (__int128)(fx - fy) * c101 + (__int128)fy * c111;
    } else {
        t = (__int128)(MLTN_Q30_ONE - fz) * c000 + (__int128)(fz - fy) * c001
          + (__int128)(fy - fx) * c011 + (__int128)fx * c111;
    }
    if (t >= 0) return (mltn_i64)((t + (__int128)MLTN_Q30_HALF) >> MLTN_Q30_SHIFT);
    return -(mltn_i64)(((-t) + (__int128)MLTN_Q30_HALF) >> MLTN_Q30_SHIFT);
}

/* Generate full 33^3 (35,937 nodes, B-fastest Q30 i32[33*33*33*3]) 3D LUT in pure integer math */
static inline int mltn_build_33_cube_q30(mltn_u32 mode, mltn_i32 *out_b_fastest_q30) {
    if (mode < MLTN_ROW_FC_709 || mode > MLTN_ROW_LUT_VELVET || !out_b_fastest_q30) return 0;
    const mltn_u32 n = MLTN_CUBE_N;
    const mltn_u32 n2 = n * n;
    for (mltn_u32 ri = 0u; ri < n; ri++) {
        mltn_i64 xr = ((mltn_i64)ri * MLTN_Q28_ONE + 16LL) / 32LL;
        for (mltn_u32 gi = 0u; gi < n; gi++) {
            mltn_i64 xg = ((mltn_i64)gi * MLTN_Q28_ONE + 16LL) / 32LL;
            for (mltn_u32 bi = 0u; bi < n; bi++) {
                mltn_i64 xb = ((mltn_i64)bi * MLTN_Q28_ONE + 16LL) / 32LL;
                mltn_i64 rgb[3];
                mltn_eval_lut_q28(mode, xr, xg, xb, rgb);
                mltn_u32 dst = (ri * n2 + gi * n + bi) * 3u;
                for (mltn_u32 c = 0u; c < 3u; c++) {
                    mltn_i64 q30 = mltn_q28_clamp01(rgb[c]) << 2u;
                    out_b_fastest_q30[dst + c] = (mltn_i32)q30;
                }
            }
        }
    }
    return 1;
}

/* Compile 33^3 B-fastest Q30 table into exact 48,128 B (0xBC00) Sony BIONZ XR IPSX binary */
static inline int mltn_compile_33_to_ipsx(const mltn_i32 *b_fastest_q30, mltn_u8 *out_bin) {
    if (!b_fastest_q30 || !out_bin) return 0;
    const mltn_u32 n = MLTN_CUBE_N;
    const mltn_u32 n2 = n * n;
    for (mltn_u32 r = 0u; r < 20u; r++) {
        mltn_u32 r0 = MLTN_CUBE33_I0[r], r1 = MLTN_CUBE33_I1[r];
        mltn_i64 fx = (mltn_i64)MLTN_CUBE33_FQ30[r];
        mltn_u32 r0_off = r0 * n2, r1_off = r1 * n2;
        mltn_u32 r_par = (r & 1u) << 2u;
        mltn_u32 r_sub = (r >> 1u) * 100u;
        for (mltn_u32 g = 0u; g < 20u; g++) {
            mltn_u32 g0 = MLTN_CUBE33_I0[g], g1 = MLTN_CUBE33_I1[g];
            mltn_i64 fy = (mltn_i64)MLTN_CUBE33_FQ30[g];
            mltn_u32 rg00 = r0_off + g0 * n, rg01 = r0_off + g1 * n;
            mltn_u32 rg10 = r1_off + g0 * n, rg11 = r1_off + g1 * n;
            mltn_u32 rg_par = r_par | ((g & 1u) << 1u);
            mltn_u32 rg_sub = r_sub + (g >> 1u) * 10u;
            for (mltn_u32 b = 0u; b < 20u; b++) {
                mltn_u32 b0 = MLTN_CUBE33_I0[b], b1 = MLTN_CUBE33_I1[b];
                mltn_i64 fz = (mltn_i64)MLTN_CUBE33_FQ30[b];
                mltn_u32 p000 = (rg00 + b0) * 3u, p001 = (rg00 + b1) * 3u;
                mltn_u32 p010 = (rg01 + b0) * 3u, p011 = (rg01 + b1) * 3u;
                mltn_u32 p100 = (rg10 + b0) * 3u, p101 = (rg10 + b1) * 3u;
                mltn_u32 p110 = (rg11 + b0) * 3u, p111 = (rg11 + b1) * 3u;
                mltn_u32 bank = rg_par | (b & 1u);
                mltn_u32 elem = rg_sub + (b >> 1u);
                mltn_u32 base_off = bank * 2000u + elem * 2u;
                for (mltn_u32 ch = 0u; ch < 3u; ch++) {
                    mltn_i64 v = mltn_tetra_q30(
                        fx, fy, fz,
                        (mltn_i64)b_fastest_q30[p000 + ch], (mltn_i64)b_fastest_q30[p001 + ch],
                        (mltn_i64)b_fastest_q30[p010 + ch], (mltn_i64)b_fastest_q30[p011 + ch],
                        (mltn_i64)b_fastest_q30[p100 + ch], (mltn_i64)b_fastest_q30[p101 + ch],
                        (mltn_i64)b_fastest_q30[p110 + ch], (mltn_i64)b_fastest_q30[p111 + ch]);
                    if (v < 0LL) v = 0LL;
                    else if (v > MLTN_Q30_ONE) v = MLTN_Q30_ONE;
                    mltn_i64 q = (((v + 537LL) * 8192LL) + MLTN_Q30_HALF) >> MLTN_Q30_SHIFT;
                    if (q < 0LL) q = 0LL;
                    else if (q > 8192LL) q = 8192LL;
                    mltn_put_le16(out_bin + ch * 16000u + base_off, (mltn_u16)q);
                }
            }
        }
    }
    for (mltn_u32 i = 0u; i < 31u; i++) {
        mltn_put_le32(out_bin + MLTN_IPSX_SRAM_SIZE + 4u * i, MLTN_IPSX_REG_WORDS[i]);
    }
    mltn_put_le32(out_bin + MLTN_IPSX_SRAM_SIZE + MLTN_IPSX_REG_SIZE, 0u);
    return 1;
}

/* Direct analytical 20^3 IPSX hardware binary synthesizer (48 KB RAM, 0 discretization loss!) */
static inline int mltn_synth_ipsx_direct(mltn_u32 mode, mltn_u8 *out_bin) {
    if (mode < MLTN_ROW_FC_709 || mode > MLTN_ROW_LUT_VELVET || !out_bin) return 0;
    for (mltn_u32 r = 0u; r < 20u; r++) {
        mltn_i64 xr = (mltn_i64)MLTN_IPSX_KNOTS_Q28[r];
        mltn_u32 r_par = (r & 1u) << 2u;
        mltn_u32 r_sub = (r >> 1u) * 100u;
        for (mltn_u32 g = 0u; g < 20u; g++) {
            mltn_i64 xg = (mltn_i64)MLTN_IPSX_KNOTS_Q28[g];
            mltn_u32 rg_par = r_par | ((g & 1u) << 1u);
            mltn_u32 rg_sub = r_sub + (g >> 1u) * 10u;
            for (mltn_u32 b = 0u; b < 20u; b++) {
                mltn_i64 rgb[3];
                mltn_eval_lut_q28(mode, xr, xg, (mltn_i64)MLTN_IPSX_KNOTS_Q28[b], rgb);
                mltn_u32 bank = rg_par | (b & 1u);
                mltn_u32 elem = rg_sub + (b >> 1u);
                mltn_u32 base_off = bank * 2000u + elem * 2u;
                for (mltn_u32 ch = 0u; ch < 3u; ch++) {
                    mltn_i64 val = mltn_q28_clamp01(rgb[ch]);
                    mltn_i64 q = (((val + 134LL) * 8192LL) + MLTN_Q28_HALF) >> MLTN_Q28_SHIFT;
                    if (q < 0LL) q = 0LL;
                    else if (q > 8192LL) q = 8192LL;
                    mltn_put_le16(out_bin + ch * 16000u + base_off, (mltn_u16)q);
                }
            }
        }
    }
    for (mltn_u32 i = 0u; i < 31u; i++) {
        mltn_put_le32(out_bin + MLTN_IPSX_SRAM_SIZE + 4u * i, MLTN_IPSX_REG_WORDS[i]);
    }
    mltn_put_le32(out_bin + MLTN_IPSX_SRAM_SIZE + MLTN_IPSX_REG_SIZE, 0u);
    return 1;
}

/* =========================================================================
 * 5. Pure-Integer PRC L1 Descriptor Parser (Banks 1/2/3) & Sheen+Shadow Spot Meter
 * ========================================================================= */

#define MLTN_BANK_LINUX_DRAM    1u /* 0x400000000..0x500000000 (/dev/mem PROT_READ) */
#define MLTN_BANK_CP_DRAM_5G    2u /* 0x500000000..0x57E000000 (RO sen_dma_transfer dir==0) */
#define MLTN_BANK_CP_DRAM_8G    3u /* 0x800000000..0x880000000 (RO sen_dma_transfer dir==0) */

typedef struct mltn_prc_desc {
    mltn_u64 y_phys;
    mltn_u32 valid_w, valid_h, canvas_w, row_stride, cp_addr, bank;
} mltn_prc_desc_t;

static inline int mltn_parse_prc_lvl(const mltn_u8 *lvl16, mltn_prc_desc_t *out) {
    if (!lvl16 || !out) return 0;
    mltn_u64 phys     = mltn_le64(lvl16 + 0x00u);
    mltn_u32 canvas_w = mltn_le16(lvl16 + 0x08u);
    mltn_u32 height   = mltn_le16(lvl16 + 0x0Au);
    mltn_u32 valid_w  = mltn_le16(lvl16 + 0x0Cu);
    mltn_u32 valid_h  = mltn_le16(lvl16 + 0x0Eu);
    if (valid_w < 320u || valid_w > canvas_w || canvas_w > 384u) return 0;
    if ((valid_w & 1u) != 0u || (canvas_w & 1u) != 0u) return 0;
    if (valid_h < 120u || valid_h > height || height > 256u) return 0;
    if (phys == 0ULL || (phys & 0x3FULL) != 0ULL) return 0;
    mltn_u32 stride = canvas_w * 2u;
    mltn_u64 span   = (mltn_u64)stride * (mltn_u64)valid_h;
    mltn_u32 cp_addr = 0u, bank = 0u;
    if (phys >= 0x400000000ULL && phys + span <= 0x500000000ULL) {
        cp_addr = 0u;
        bank = MLTN_BANK_LINUX_DRAM;
    } else if (phys >= 0x500000000ULL && phys + span <= 0x57E000000ULL) {
        cp_addr = (mltn_u32)(0x80000000ULL + (phys - 0x500000000ULL));
        bank = MLTN_BANK_CP_DRAM_5G;
    } else if (phys >= 0x800000000ULL && phys + span <= 0x880000000ULL) {
        cp_addr = (mltn_u32)(phys - 0x800000000ULL);
        bank = MLTN_BANK_CP_DRAM_8G;
    } else {
        return 0;
    }
    out->y_phys = phys; out->valid_w = valid_w; out->valid_h = valid_h;
    out->canvas_w = canvas_w; out->row_stride = stride;
    out->cp_addr = cp_addr; out->bank = bank;
    return 1;
}

typedef struct mltn_spot_reading {
    mltn_u32 spot_ire;         /* 0..100 center spot median IRE */
    mltn_u32 sheen_ire;        /* 0..100 specular highlight p95 IRE */
    mltn_u32 floor_ire;        /* 0..100 shadow floor p05 IRE */
    mltn_u32 mst_band;         /* MLTN_BAND_* for active curve (Rec.709 vs S-Log3) */
    mltn_u32 contrast_dev_x10; /* Mixed-tone contrast spread in 0.1 EV */
    mltn_u32 is_slog3;         /* 0 = Rec.709, 1 = S-Log3 */
} mltn_spot_reading_t;

static inline mltn_u32 mltn_hist_percentile(const mltn_u32 hist[256], mltn_u32 total, mltn_u32 pct_num, mltn_u32 pct_den) {
    if (total == 0u || pct_den == 0u) return 0u;
    mltn_u32 target = (total * pct_num) / pct_den;
    mltn_u32 acc = 0u;
    for (mltn_u32 v = 0u; v < 256u; v++) {
        acc += hist[v];
        if (acc > target) return v;
    }
    return 255u;
}

static inline mltn_i64 mltn_ire_to_lin_approx_q28(mltn_u32 ire, mltn_u32 is_slog3) {
    if (ire == 0u) ire = 1u;
    if (ire > 100u) ire = 100u;
    mltn_i64 x = (((mltn_i64)ire << MLTN_Q28_SHIFT) + 50LL) / 100LL;
    if (is_slog3) {
        mltn_i64 v = mltn_slog3_to_lin_q28(x);
        return (v > 268435LL) ? v : 268435LL;
    }
    mltn_i64 lin = mltn_q28_pow(x, 590558003LL); /* 2.2 * 2^28 */
    return (lin > 268435LL) ? lin : 268435LL;
}

static inline int mltn_analyze_spot_y8(const mltn_u8 *spot_y, mltn_u32 n_spot,
                                       const mltn_u8 *frame_y, mltn_u32 n_frame,
                                       mltn_u32 is_slog3, mltn_spot_reading_t *out) {
    if (!spot_y || n_spot == 0u || !out) return 0;
    mltn_u32 shist[256], fhist[256];
    mltn_zero(shist, (mltn_u32)sizeof(shist));
    mltn_zero(fhist, (mltn_u32)sizeof(fhist));
    for (mltn_u32 i = 0u; i < n_spot; i++) shist[spot_y[i]]++;
    if (frame_y && n_frame > 0u) {
        for (mltn_u32 i = 0u; i < n_frame; i++) fhist[frame_y[i]]++;
    } else {
        mltn_copy(fhist, shist, (mltn_u32)sizeof(shist));
        n_frame = n_spot;
    }

    mltn_u32 y_med   = mltn_hist_percentile(shist, n_spot, 50u, 100u);
    mltn_u32 y_sheen = mltn_hist_percentile(shist, n_spot, 95u, 100u);
    mltn_u32 y_floor = mltn_hist_percentile(fhist, n_frame, 5u, 100u);

    mltn_u32 spot_ire10  = (y_med   <= 16u) ? 0u : ((y_med   >= 235u) ? 1000u : (((y_med   - 16u) * 1000u + 109u) / 219u));
    mltn_u32 sheen_ire10 = (y_sheen <= 16u) ? 0u : ((y_sheen >= 235u) ? 1000u : (((y_sheen - 16u) * 1000u + 109u) / 219u));
    mltn_u32 floor_ire10 = (y_floor <= 16u) ? 0u : ((y_floor >= 235u) ? 1000u : (((y_floor - 16u) * 1000u + 109u) / 219u));

    out->spot_ire  = (spot_ire10 + 5u) / 10u;
    out->sheen_ire = (sheen_ire10 + 5u) / 10u;
    out->floor_ire = (floor_ire10 + 5u) / 10u;
    out->is_slog3  = is_slog3 ? 1u : 0u;
    out->mst_band  = is_slog3 ? mltn_classify_mst_slog3_ire10(spot_ire10)
                              : mltn_classify_mst_709_ire10(spot_ire10);

    mltn_u32 lo_ire = (out->spot_ire > 2u) ? out->spot_ire : 2u;
    mltn_u32 hi_ire = (out->sheen_ire > lo_ire) ? out->sheen_ire : lo_ire;
    mltn_i64 lin_hi = mltn_ire_to_lin_approx_q28(hi_ire, is_slog3);
    mltn_i64 lin_lo = mltn_ire_to_lin_approx_q28(lo_ire, is_slog3);
    mltn_i64 dev_q28 = mltn_q28_log2(mltn_q28_div(lin_hi, lin_lo));
    if (dev_q28 < 0LL) dev_q28 = 0LL;
    mltn_u32 dev_x10 = (mltn_u32)(((mltn_u64)dev_q28 * 10ULL + (mltn_u64)MLTN_Q28_HALF) >> MLTN_Q28_SHIFT);
    if (dev_x10 > 150u) dev_x10 = 150u;
    out->contrast_dev_x10 = dev_x10;
    return 1;
}

static inline void mltn_format_spot_toast(char out[48], const mltn_spot_reading_t *r) {
    static const char band_names_z[] =
        "CRUSH!\0"
        "FLOOR\0"
        "MST 8-10\0"
        "MST 5-7\0"
        "SHEEN\0"
        "MST 1-4\0"
        "MID-HI\0"
        "CLIP!\0";
    if (!out || !r) return;
    mltn_u32 b = (r->mst_band <= MLTN_BAND_CLIP) ? r->mst_band : MLTN_BAND_CONTEXT;
    mltn_u32 p = 0u;
    p = mltn_append_str(out, p, 48u, "SPOT ");
    p = mltn_append_u32(out, p, 48u, r->spot_ire);
    p = mltn_append_str(out, p, 48u, "% \xc2\xb7 ");
    p = mltn_append_str(out, p, 48u, mltn_zstr_nth(band_names_z, b));
    p = mltn_append_str(out, p, 48u, " \xc2\xb7 SHN ");
    p = mltn_append_u32(out, p, 48u, r->sheen_ire);
    p = mltn_append_str(out, p, 48u, "% \xc2\xb7 ");
    p = mltn_append_u32(out, p, 48u, r->contrast_dev_x10 / 10u);
    p = mltn_append_str(out, p, 48u, ".");
    p = mltn_append_u32(out, p, 48u, r->contrast_dev_x10 % 10u);
    (void)mltn_append_str(out, p, 48u, "dEV");
}

/* Lock-free peer telemetry exported at H.data + 0x0200 ('MLTN' v1) */
#define MLTN_PEER_TELEM_OFF     0x0200u
typedef struct mltn_peer_telem {
    mltn_u32 magic;
    mltn_u32 version;
    mltn_u32 active_mode;
    mltn_u32 hw_slot;
    mltn_u32 spot_ire;
    mltn_u32 sheen_ire;
    mltn_u32 floor_ire;
    mltn_u32 mst_band;
    mltn_u32 contrast_dev_x10;
    mltn_u32 spot_seq;
} mltn_peer_telem_t;

#include "natv_card_bus.h"

/* =========================================================================
 * 6. Wave 41 NATV Passive Corner Pill Helpers (<= 19 pure 7-bit ASCII chars)
 * ========================================================================= */
static inline void mltn_format_natv_pill(char out[NATV_PILL_TEXT_CAP],
                                         mltn_u32 mode,
                                         mltn_u32 has_spot,
                                         mltn_u32 mst_band,
                                         mltn_u32 spot_ire) {
    if (!out) return;
    out[0] = '\0';
    if (has_spot) {
        static const char spot_bands_z[] =
            "CRUSH\0"
            "FLOOR\0"
            "8-10\0"
            "5-7\0"
            "SHEEN\0"
            "1-4\0"
            "MID\0"
            "CLIP\0";
        mltn_u32 b = (mst_band <= MLTN_BAND_CLIP) ? mst_band : MLTN_BAND_CONTEXT;
        mltn_u32 ire = (spot_ire <= 100u) ? spot_ire : 100u;
        mltn_u32 p = 0u;
        p = mltn_append_str(out, p, NATV_PILL_TEXT_CAP, "MST ");
        p = mltn_append_str(out, p, NATV_PILL_TEXT_CAP, mltn_zstr_nth(spot_bands_z, b));
        p = mltn_append_str(out, p, NATV_PILL_TEXT_CAP, " * ");
        p = mltn_append_u32(out, p, NATV_PILL_TEXT_CAP, ire);
        (void)mltn_append_str(out, p, NATV_PILL_TEXT_CAP, " IRE");
        return;
    }
    if (mode < MLTN_ROW_FC_709 || mode > MLTN_ROW_SPOT_METER) return;
    static const char mode_pills_z[] =
        "MST 1-10 * FC 709\0"
        "MST 1-10 * FC LOG3\0"
        "MST 5-10 * 500T\0"
        "MST 6-10 * PORTRA\0"
        "MST 1-10 * MIXED\0"
        "MST 6-10 * VELVET\0"
        "MST 1-10 * SPOT\0";
    (void)mltn_append_str(out, 0u, NATV_PILL_TEXT_CAP, mltn_zstr_nth(mode_pills_z, mode - 1u));
}

#define MLTN_PILL_OK            0u
#define MLTN_PILL_NEED_LOG      1u
#define MLTN_PILL_NEED_MOVIE    2u

static inline natv_u32 mltn_natv_publish_status_pill(mltn_u64 appfw_base,
                                                     mltn_u32 status_flag) {
    volatile struct natv_bus *bus = natv_discover_bus((natv_u64)appfw_base);
    if (!bus) return 0u;
    const char *txt = (status_flag == MLTN_PILL_NEED_MOVIE) ? "MST * MOVIE+LOG" : "MST * TURN ON LOG";
    return natv_publish_pill(bus, NATV_SRC_MELANIN, NATV_ACCENT_WARN,
                             NATV_PF_SHOW_REC, 0u, 0u, txt);
}

static inline natv_u32 mltn_natv_publish_pill(mltn_u64 appfw_base,
                                              mltn_u32 mode,
                                              mltn_u32 has_spot,
                                              mltn_u32 mst_band,
                                              mltn_u32 spot_ire) {
    volatile struct natv_bus *bus = natv_discover_bus((natv_u64)appfw_base);
    if (!bus) return 0u;
    if (mode == MLTN_ROW_OFF || mode >= MLTN_NROWS) {
        (void)natv_clear_pill(bus, NATV_SRC_MELANIN);
        (void)natv_clear_card(bus, NATV_SRC_MELANIN);
        return 0u;
    }
    char text[NATV_PILL_TEXT_CAP];
    mltn_format_natv_pill(text, mode, has_spot, mst_band, spot_ire);
    if (text[0] == '\0') return 0u;
    return natv_publish_pill(bus, NATV_SRC_MELANIN, NATV_ACCENT_GOLD,
                             NATV_PF_SHOW_REC, 0u, 0u, text);
}

static inline void mltn_natv_clear_all(mltn_u64 appfw_base) {
    volatile struct natv_bus *bus = natv_discover_bus((natv_u64)appfw_base);
    if (!bus) return;
    (void)natv_clear_pill(bus, NATV_SRC_MELANIN);
    (void)natv_clear_card(bus, NATV_SRC_MELANIN);
}

#endif /* MELANIN_TONE_CORE_H */
