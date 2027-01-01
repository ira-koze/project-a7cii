/*
 * provenance_sign_core.h — Wave 54 Local RFC 8032 Ed25519 + SHA-256 Capture Provenance Core
 * Target: Sony ILCE-7CM2 (a7C II, Firmware Ver. 2.01, ARMv8.0-A Cortex-A53) & Host Tests
 *
 * Strictly freestanding, pure integer, zero-libc, zero-heap, zero-FP/SIMD, zero-ADRP,
 * zero-LSE, zero-ABS64, zero-NVRAM, zero-NAND.
 *
 * Canonical deterministic claim JSON signed with RFC 8032 Ed25519:
 *   {"schema":"a7cii-prov-v1","camera":"ILCE-7CM2","fw":"2.01","file":"<name>","size":<bytes>,"sha256":"<64hex>","utc":<epoch>,"pubkey":"<64hex>"}
 * Sidecar file written atomically to <media>.prov.json:
 *   {"claim":<canonical_claim_json>,"sig":"<128hex>"}
 *
 * SPDX-License-Identifier: GPL-3.0-only
 */
#ifndef A7CII_PROVENANCE_SIGN_CORE_H
#define A7CII_PROVENANCE_SIGN_CORE_H

#include <stddef.h>
#include <stdint.h>
#include "ed25519_freestanding.h"
#include "fsys_sd_common.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef uint8_t  prov_u8;
typedef uint16_t prov_u16;
typedef uint32_t prov_u32;
typedef int32_t  prov_i32;
typedef uint64_t prov_u64;
typedef int64_t  prov_i64;

#define PROV_MAGIC               0x564F5250u /* 'PROV' */
#define PROV_VERSION             1u
#define PROV_NROWS               6u
#define PROV_UX_SRC_ID           66u         /* Unique UXMB toast source ID */

/* Menu row indices (aliases 1729..1734 @ 0x059DB690, donor leaf 0x05A276A8 didx=0x01B4) */
#define PROV_ROW_OFF             0u /* Off */
#define PROV_ROW_STILLS          1u /* Sign Stills (JPG/ARW) */
#define PROV_ROW_ALL             2u /* Sign All (Stills+Video) */
#define PROV_ROW_SIGN_NOW        3u /* Sign Last Capture Now */
#define PROV_ROW_ROTATE_KEY      4u /* Init / Rotate Key */
#define PROV_ROW_VERIFY_LAST     5u /* Verify Last Sidecar */

/* Runtime error codes */
#define PROV_ERR_NONE            0u
#define PROV_ERR_NO_SD           1u
#define PROV_ERR_KEY_IO          2u
#define PROV_ERR_NO_MEDIA        3u
#define PROV_ERR_HASH_IO         4u
#define PROV_ERR_SIDECAR_IO      5u
#define PROV_ERR_MMAP            6u
#define PROV_ERR_PREEMPT         7u
#define PROV_ERR_VERIFY_FAIL     8u
#define PROV_ERR_NO_SIDECAR      9u
#define PROV_ERR_FD_LIMIT        10u

/* Bounded I/O, safety, and poll constants */
#define PROV_IO_CHUNK_BYTES      16384u  /* 16 KiB streaming SHA-256 buffer (handles 65MB ARW / multi-GB MP4) */
#define PROV_MAX_OPEN_FDS        3u
#define PROV_FSYS_FIND_CTX_BYTES 0xC80u  /* 3,200 B > 0xC28 B memset by Ver. 2.01 Fsys_FindFirst */
#define PROV_CLAIM_CAP           512u
#define PROV_SIDECAR_CAP         768u
#define PROV_VERIFY_BUF_CAP      2048u
#define PROV_TICK_MS             125u    /* 8 Hz lazy poll when armed */
#define PROV_STABLE_POLLS        2u      /* >= 250 ms size-stability barrier before auto-sign */
#define PROV_AARCH64_O_DIRECTORY 0x4000L

/* Lazy anonymous mmap scratch workspace (freed to 0 pages when Off / L38) */
typedef struct {
    prov_u8 io_buf[PROV_IO_CHUNK_BYTES];
    union {
        prov_u8 dirent_buf[4096u];
        prov_u8 fsys_find_ctx[PROV_FSYS_FIND_CTX_BYTES];
    } dir_io;
    char claim_buf[PROV_CLAIM_CAP];
    char sidecar_buf[PROV_SIDECAR_CAP];
    char verify_buf[PROV_VERIFY_BUF_CAP];
    char scan_dir_best[32u];
    char scan_file_best[68u];
    char cand_path[160u];
    char tmp_path[192u];
    char sc_path[192u];
    char key_path[96u];
    char pub_path[96u];
    char dir_a[64u];
    char dir_b[64u];
} prov_scratch_t;

/* 2-poll size stability barrier (prevents hashing an in-flight ARW or MP4) */
typedef struct {
    char     cand_path[160u];
    prov_u64 cand_size;
    prov_u32 stable_polls;
    prov_u32 pad0;
} prov_stability_t;

/* Parsed sidecar representation for on-camera & host verification */
typedef struct {
    prov_u64 size;
    prov_u64 utc;
    prov_u8  sha256[32u];
    prov_u8  pubkey[32u];
    prov_u8  sig[64u];
    prov_u32 claim_off;
    prov_u32 claim_len;
    char     filename[68u];
} prov_parsed_sidecar_t;

/* -------------------------------------------------------------------------
 * Freestanding string, path, hex & decimal helpers (0 libc, 0 ABS64 ptrs)
 * ------------------------------------------------------------------------- */
static inline void prov_zero(void *dst, prov_u32 n) {
    ed_zero(dst, (size_t)n);
}

static inline void prov_copy(void *dst, const void *src, prov_u32 n) {
    ed_copy(dst, src, (size_t)n);
}

static inline prov_u32 prov_strlen(const char *s) {
    if (!s) return 0u;
    prov_u32 n = 0u;
    while (s[n] != '\0') ++n;
    return n;
}

static inline char prov_upper(char c) {
    return (c >= 'a' && c <= 'z') ? (char)(c - 'a' + 'A') : c;
}

static inline int prov_strcmp_ascii(const char *a, const char *b) {
    if (!a && !b) return 0;
    if (!a) return -1;
    if (!b) return 1;
    while (*a != '\0' && *a == *b) { ++a; ++b; }
    return (int)(prov_u8)(*a) - (int)(prov_u8)(*b);
}

static inline int prov_streq(const char *a, const char *b) {
    return prov_strcmp_ascii(a, b) == 0 ? 1 : 0;
}

static inline const char *prov_zstr_nth(const char *pool, prov_u32 idx) {
    const char *p = pool;
    for (prov_u32 i = 0u; i < idx; ++i) {
        while (*p != '\0') ++p;
        ++p;
    }
    return p;
}

static inline const char *prov_basename_only(const char *path) {
    if (!path || path[0] == '\0') return (const char *)0;
    const char *last = path;
    for (const char *p = path; *p != '\0'; ++p) {
        if (*p == '/' || *p == '\\') last = p + 1;
    }
    return (last[0] != '\0') ? last : (const char *)0;
}

static inline prov_u32 prov_join_path(char *dst, prov_u32 cap, const char *a, const char *b) {
    if (!dst || cap == 0u) return 0u;
    dst[0] = '\0';
    if (!a || !b) return 0u;
    prov_u32 la = prov_strlen(a);
    prov_u32 lb = prov_strlen(b);
    prov_u32 need_sep = (la > 0u && a[la - 1u] != '/' && b[0] != '/') ? 1u : 0u;
    if (la + need_sep + lb + 1u > cap) return 0u;
    prov_u32 pos = 0u;
    for (prov_u32 i = 0u; i < la; ++i) dst[pos++] = a[i];
    if (need_sep) dst[pos++] = '/';
    for (prov_u32 i = 0u; i < lb; ++i) dst[pos++] = b[i];
    dst[pos] = '\0';
    return pos;
}

static inline prov_u32 prov_append_str(char *dst, prov_u32 cap, prov_u32 pos, const char *s) {
    if (!dst || !s || pos >= cap) return 0u;
    while (*s != '\0') {
        if (pos + 1u >= cap) return 0u;
        dst[pos++] = *s++;
    }
    dst[pos] = '\0';
    return pos;
}

static inline prov_u32 prov_append_ch(char *dst, prov_u32 cap, prov_u32 pos, char c) {
    if (!dst || pos + 1u >= cap) return 0u;
    dst[pos++] = c;
    dst[pos] = '\0';
    return pos;
}

static inline void prov_hex_encode(const prov_u8 *src, prov_u32 n, char *dst) {
    static const char k_hex[] = "0123456789abcdef";
    for (prov_u32 i = 0u; i < n; ++i) {
        dst[2u * i]      = k_hex[(src[i] >> 4u) & 0xFu];
        dst[2u * i + 1u] = k_hex[ src[i]        & 0xFu];
    }
    dst[2u * n] = '\0';
}

static inline int prov_hex_nibble(char c) {
    if (c >= '0' && c <= '9') return (int)(c - '0');
    if (c >= 'a' && c <= 'f') return (int)(c - 'a' + 10);
    if (c >= 'A' && c <= 'F') return (int)(c - 'A' + 10);
    return -1;
}

static inline int prov_hex_decode(const char *hex, prov_u8 *dst, prov_u32 out_bytes) {
    if (!hex || !dst) return 0;
    for (prov_u32 i = 0u; i < out_bytes; ++i) {
        int hi = prov_hex_nibble(hex[2u * i]);
        int lo = prov_hex_nibble(hex[2u * i + 1u]);
        if (hi < 0 || lo < 0) return 0;
        dst[i] = (prov_u8)((hi << 4) | lo);
    }
    return 1;
}

static inline prov_u32 prov_u64_to_dec(prov_u64 v, char *dst, prov_u32 cap) {
    if (!dst || cap < 2u) return 0u;
    char tmp[24];
    prov_u32 n = 0u;
    do {
        tmp[n++] = (char)('0' + (v % 10ULL));
        v /= 10ULL;
    } while (v != 0ULL && n < 22u);
    if (n + 1u > cap) return 0u;
    for (prov_u32 i = 0u; i < n; ++i) dst[i] = tmp[n - 1u - i];
    dst[n] = '\0';
    return n;
}

static inline int prov_dec_to_u64(const char *s, prov_u32 len, prov_u64 *out) {
    if (!s || !out || len == 0u || len > 20u) return 0;
    prov_u64 v = 0ULL;
    for (prov_u32 i = 0u; i < len; ++i) {
        if (s[i] < '0' || s[i] > '9') return 0;
        prov_u64 d = (prov_u64)(s[i] - '0');
        if (v > (0xFFFFFFFFFFFFFFFFULL - d) / 10ULL) return 0;
        v = v * 10ULL + d;
    }
    *out = v;
    return 1;
}

/* -------------------------------------------------------------------------
 * Media filename & Sony DCF folder classification
 * ------------------------------------------------------------------------- */
static inline int prov_ends_with_ci(const char *s, const char *ext) {
    prov_u32 ls = prov_strlen(s);
    prov_u32 le = prov_strlen(ext);
    if (ls <= le) return 0;
    for (prov_u32 i = 0u; i < le; ++i) {
        if (prov_upper(s[ls - le + i]) != prov_upper(ext[i])) return 0;
    }
    return 1;
}

/* Standard Sony DCF folder inside DCIM: e.g. 100MSDCF, 105UHDR, 105DIPT */
static inline int prov_is_dcim_folder(const char *name) {
    if (!name || prov_strlen(name) != 8u) return 0;
    if (name[0] < '1' || name[0] > '9') return 0;
    if (name[1] < '0' || name[1] > '9') return 0;
    if (name[2] < '0' || name[2] > '9') return 0;
    for (prov_u32 i = 3u; i < 8u; ++i) {
        char c = prov_upper(name[i]);
        int ok = ((c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_');
        if (!ok) return 0;
    }
    return 1;
}

static inline int prov_is_safe_media_name(const char *name) {
    if (!name || name[0] == '\0' || name[0] == '.') return 0;
    prov_u32 n = prov_strlen(name);
    if (n < 5u || n > 64u) return 0;
    for (prov_u32 i = 0u; i < n; ++i) {
        char c = name[i];
        if ((prov_u8)c < 0x21u || (prov_u8)c > 0x7Eu) return 0;
        if (c == '"' || c == '\\' || c == '/' || c == ':') return 0;
    }
    if (prov_ends_with_ci(name, ".PROV.JSON") || prov_ends_with_ci(name, ".TMP")) return 0;
    return 1;
}

static inline int prov_is_still_media(const char *name) {
    if (!prov_is_safe_media_name(name)) return 0;
    return (prov_ends_with_ci(name, ".JPG") ||
            prov_ends_with_ci(name, ".JPEG") ||
            prov_ends_with_ci(name, ".ARW") ||
            prov_ends_with_ci(name, ".HIF")) ? 1 : 0;
}

static inline int prov_is_video_media(const char *name) {
    if (!prov_is_safe_media_name(name)) return 0;
    return (prov_ends_with_ci(name, ".MP4") ||
            prov_ends_with_ci(name, ".MOV")) ? 1 : 0;
}

static inline int prov_is_signable_media(const char *name, prov_u32 mode) {
    if (mode == PROV_ROW_STILLS) return prov_is_still_media(name);
    if (mode == PROV_ROW_ALL || mode == PROV_ROW_SIGN_NOW) {
        return (prov_is_still_media(name) || prov_is_video_media(name)) ? 1 : 0;
    }
    return 0;
}

/* -------------------------------------------------------------------------
 * 2-poll size stability barrier (guards against hashing an active write)
 * ------------------------------------------------------------------------- */
static inline void prov_barrier_reset(prov_stability_t *b) {
    if (!b) return;
    prov_zero(b, (prov_u32)sizeof(*b));
}

static inline int prov_barrier_observe(prov_stability_t *b, const char *path, prov_u64 size) {
    if (!b || !path || path[0] == '\0' || size == 0ULL) {
        prov_barrier_reset(b);
        return 0;
    }
    prov_u32 lp = prov_strlen(path);
    if (lp >= (prov_u32)sizeof(b->cand_path)) {
        prov_barrier_reset(b);
        return 0;
    }
    if (prov_streq(b->cand_path, path) && b->cand_size == size) {
        if (b->stable_polls < 1000u) b->stable_polls++;
    } else {
        prov_copy(b->cand_path, path, lp + 1u);
        b->cand_size    = size;
        b->stable_polls = 1u;
    }
    return (b->stable_polls >= PROV_STABLE_POLLS) ? 1 : 0;
}

/* -------------------------------------------------------------------------
 * Entropy mixing helper (used if Linux getrandom returns < 32 B)
 * ------------------------------------------------------------------------- */
static inline void prov_mix_fallback_seed(const prov_u8 raw_ent[32], prov_u32 raw_len,
                                          prov_u64 rt_sec, prov_u64 rt_nsec,
                                          prov_u64 mono_sec, prov_u64 mono_nsec,
                                          prov_u64 salt_a, prov_u64 salt_b,
                                          prov_u8 seed_out[32]) {
    static const char k_dom[] = "A7CII-PROV-SEED-V1";
    prov_u8 buf[32u + 48u];
    prov_zero(buf, (prov_u32)sizeof(buf));
    if (raw_ent && raw_len > 0u) {
        prov_u32 cp = (raw_len > 32u) ? 32u : raw_len;
        prov_copy(buf, raw_ent, cp);
    }
    ed_put_be64(buf + 32u, rt_sec);
    ed_put_be64(buf + 40u, rt_nsec);
    ed_put_be64(buf + 48u, mono_sec);
    ed_put_be64(buf + 56u, mono_nsec);
    ed_put_be64(buf + 64u, salt_a);
    ed_put_be64(buf + 72u, salt_b);

    prov_u8 digest[64u];
    ed_sha512_ctx st;
    ed_sha512_init(&st);
    ed_sha512_update(&st, (const prov_u8 *)k_dom, 18u);
    ed_sha512_update(&st, buf, (size_t)sizeof(buf));
    ed_sha512_final(&st, digest);
    ed_copy(seed_out, digest, 32u);
    ed_wipe(digest, sizeof(digest));
    ed_wipe(buf, sizeof(buf));
}

/* -------------------------------------------------------------------------
 * Canonical Deterministic Claim JSON & Sidecar Builder
 * Exact schema:
 *   {"schema":"a7cii-prov-v1","camera":"ILCE-7CM2","fw":"2.01","file":"<name>","size":<bytes>,"sha256":"<64hex>","utc":<epoch>,"pubkey":"<64hex>"}
 * ------------------------------------------------------------------------- */
static inline prov_u32 prov_build_claim_json(char *out, prov_u32 cap,
                                             const char *filename,
                                             prov_u64 file_size,
                                             const prov_u8 sha256_bin[32],
                                             prov_u64 utc_epoch,
                                             const prov_u8 pubkey_bin[32]) {
    if (!out || cap < 256u || !filename || !sha256_bin || !pubkey_bin) return 0u;
    if (!prov_is_safe_media_name(filename)) return 0u;

    char sz_dec[24], utc_dec[24], sha_hex[65], pk_hex[65];
    if (prov_u64_to_dec(file_size, sz_dec, (prov_u32)sizeof(sz_dec)) == 0u) return 0u;
    if (prov_u64_to_dec(utc_epoch, utc_dec, (prov_u32)sizeof(utc_dec)) == 0u) return 0u;
    prov_hex_encode(sha256_bin, 32u, sha_hex);
    prov_hex_encode(pubkey_bin, 32u, pk_hex);

    static const char p0[] = "{\"schema\":\"a7cii-prov-v1\",\"camera\":\"ILCE-7CM2\",\"fw\":\"2.01\",\"file\":\"";
    static const char p1[] = "\",\"size\":";
    static const char p2[] = ",\"sha256\":\"";
    static const char p3[] = "\",\"utc\":";
    static const char p4[] = ",\"pubkey\":\"";
    static const char p5[] = "\"}";

    prov_u32 pos = 0u;
    out[0] = '\0';
    if ((pos = prov_append_str(out, cap, pos, p0)) == 0u) return 0u;
    if ((pos = prov_append_str(out, cap, pos, filename)) == 0u) return 0u;
    if ((pos = prov_append_str(out, cap, pos, p1)) == 0u) return 0u;
    if ((pos = prov_append_str(out, cap, pos, sz_dec)) == 0u) return 0u;
    if ((pos = prov_append_str(out, cap, pos, p2)) == 0u) return 0u;
    if ((pos = prov_append_str(out, cap, pos, sha_hex)) == 0u) return 0u;
    if ((pos = prov_append_str(out, cap, pos, p3)) == 0u) return 0u;
    if ((pos = prov_append_str(out, cap, pos, utc_dec)) == 0u) return 0u;
    if ((pos = prov_append_str(out, cap, pos, p4)) == 0u) return 0u;
    if ((pos = prov_append_str(out, cap, pos, pk_hex)) == 0u) return 0u;
    if ((pos = prov_append_str(out, cap, pos, p5)) == 0u) return 0u;
    return pos;
}

static inline prov_u32 prov_sign_and_build_sidecar(char *sidecar_out, prov_u32 sidecar_cap,
                                                   char *claim_out, prov_u32 claim_cap,
                                                   const prov_u8 seed[32],
                                                   const prov_u8 pubkey[32],
                                                   const char *filename,
                                                   prov_u64 file_size,
                                                   const prov_u8 sha256_bin[32],
                                                   prov_u64 utc_epoch,
                                                   prov_u8 sig_out[64]) {
    if (!sidecar_out || !claim_out || !seed || !pubkey || !sig_out) return 0u;
    prov_u32 clen = prov_build_claim_json(claim_out, claim_cap,
                                          filename, file_size, sha256_bin, utc_epoch, pubkey);
    if (clen == 0u) return 0u;

    ed25519_sign_with_pk(seed, pubkey, (const prov_u8 *)claim_out, (size_t)clen, sig_out);

    char sig_hex[129];
    prov_hex_encode(sig_out, 64u, sig_hex);

    static const char s0[] = "{\"claim\":";
    static const char s1[] = ",\"sig\":\"";
    static const char s2[] = "\"}\n";

    prov_u32 pos = 0u;
    sidecar_out[0] = '\0';
    if ((pos = prov_append_str(sidecar_out, sidecar_cap, pos, s0)) == 0u) return 0u;
    if ((pos = prov_append_str(sidecar_out, sidecar_cap, pos, claim_out)) == 0u) return 0u;
    if ((pos = prov_append_str(sidecar_out, sidecar_cap, pos, s1)) == 0u) return 0u;
    if ((pos = prov_append_str(sidecar_out, sidecar_cap, pos, sig_hex)) == 0u) return 0u;
    if ((pos = prov_append_str(sidecar_out, sidecar_cap, pos, s2)) == 0u) return 0u;
    return pos;
}

/* -------------------------------------------------------------------------
 * Freestanding Sidecar JSON Parser & On-Camera Verifier (Row 5)
 * ------------------------------------------------------------------------- */
static inline int prov_find_sub(const char *hay, prov_u32 hlen, const char *needle, prov_u32 *pos_out) {
    prov_u32 nlen = prov_strlen(needle);
    if (!hay || !needle || nlen == 0u || hlen < nlen) return 0;
    for (prov_u32 i = 0u; i + nlen <= hlen; ++i) {
        prov_u32 j = 0u;
        while (j < nlen && hay[i + j] == needle[j]) ++j;
        if (j == nlen) {
            *pos_out = i;
            return 1;
        }
    }
    return 0;
}

static inline int prov_parse_sidecar_json(const char *json, prov_u32 len, prov_parsed_sidecar_t *out) {
    if (!json || !out || len < 128u) return 0;
    prov_zero(out, (prov_u32)sizeof(*out));

    /* Locate verbatim claim object {...} */
    static const char k_claim[]  = "\"claim\":";
    static const char k_schema[] = "\"schema\":\"a7cii-prov-v1\"";
    static const char k_file[]   = "\"file\":\"";
    static const char k_size[]   = "\"size\":";
    static const char k_sha[]    = "\"sha256\":\"";
    static const char k_utc[]    = "\"utc\":";
    static const char k_pub[]    = "\"pubkey\":\"";
    static const char k_sig[]    = "\"sig\":\"";

    prov_u32 p = 0u;
    if (!prov_find_sub(json, len, k_claim, &p)) return 0;
    p += 8u;
    while (p < len && (json[p] == ' ' || json[p] == '\t' || json[p] == '\n' || json[p] == '\r')) ++p;
    if (p >= len || json[p] != '{') return 0;

    prov_u32 c_start = p;
    prov_u32 depth = 0u;
    int in_str = 0;
    prov_u32 c_end = 0u;
    for (prov_u32 i = c_start; i < len; ++i) {
        char c = json[i];
        if (c == '"' && (i == c_start || json[i - 1u] != '\\')) {
            in_str = !in_str;
        } else if (!in_str) {
            if (c == '{') depth++;
            else if (c == '}') {
                if (depth == 0u) return 0;
                depth--;
                if (depth == 0u) { c_end = i + 1u; break; }
            }
        }
    }
    if (c_end <= c_start) return 0;
    prov_u32 c_len = c_end - c_start;
    const char *cs = json + c_start;

    /* Verify schema token inside claim */
    prov_u32 fpos = 0u;
    if (!prov_find_sub(cs, c_len, k_schema, &fpos)) return 0;

    /* Extract filename */
    if (!prov_find_sub(cs, c_len, k_file, &fpos)) return 0;
    prov_u32 fn_st = fpos + 8u;
    prov_u32 fn_en = fn_st;
    while (fn_en < c_len && cs[fn_en] != '"') ++fn_en;
    if (fn_en >= c_len || fn_en == fn_st || (fn_en - fn_st) >= (prov_u32)sizeof(out->filename)) return 0;
    prov_copy(out->filename, cs + fn_st, fn_en - fn_st);
    out->filename[fn_en - fn_st] = '\0';

    /* Extract size */
    if (!prov_find_sub(cs, c_len, k_size, &fpos)) return 0;
    prov_u32 sz_st = fpos + 7u;
    while (sz_st < c_len && cs[sz_st] == ' ') ++sz_st;
    prov_u32 sz_en = sz_st;
    while (sz_en < c_len && cs[sz_en] >= '0' && cs[sz_en] <= '9') ++sz_en;
    if (!prov_dec_to_u64(cs + sz_st, sz_en - sz_st, &out->size)) return 0;

    /* Extract sha256 (64 hex) */
    if (!prov_find_sub(cs, c_len, k_sha, &fpos)) return 0;
    prov_u32 sh_st = fpos + 10u;
    if (sh_st + 65u > c_len || cs[sh_st + 64u] != '"') return 0;
    if (!prov_hex_decode(cs + sh_st, out->sha256, 32u)) return 0;

    /* Extract utc */
    if (!prov_find_sub(cs, c_len, k_utc, &fpos)) return 0;
    prov_u32 ut_st = fpos + 6u;
    while (ut_st < c_len && cs[ut_st] == ' ') ++ut_st;
    prov_u32 ut_en = ut_st;
    while (ut_en < c_len && cs[ut_en] >= '0' && cs[ut_en] <= '9') ++ut_en;
    if (!prov_dec_to_u64(cs + ut_st, ut_en - ut_st, &out->utc)) return 0;

    /* Extract pubkey (64 hex) */
    if (!prov_find_sub(cs, c_len, k_pub, &fpos)) return 0;
    prov_u32 pk_st = fpos + 10u;
    if (pk_st + 65u > c_len || cs[pk_st + 64u] != '"') return 0;
    if (!prov_hex_decode(cs + pk_st, out->pubkey, 32u)) return 0;

    /* Extract sig (128 hex) outside claim */
    prov_u32 rem_off = c_end;
    if (!prov_find_sub(json + rem_off, len - rem_off, k_sig, &fpos)) return 0;
    prov_u32 sg_st = rem_off + fpos + 7u;
    if (sg_st + 129u > len || json[sg_st + 128u] != '"') return 0;
    if (!prov_hex_decode(json + sg_st, out->sig, 64u)) return 0;

    out->claim_off = c_start;
    out->claim_len = c_len;
    return 1;
}

static inline int prov_verify_sidecar_digest(const char *sidecar_json, prov_u32 sidecar_len,
                                             prov_u64 actual_size,
                                             const prov_u8 actual_sha256[32],
                                             const prov_u8 *opt_expected_pk) {
    if (!sidecar_json || !actual_sha256) return 0;
    prov_parsed_sidecar_t parsed;
    if (!prov_parse_sidecar_json(sidecar_json, sidecar_len, &parsed)) return 0;
    if (parsed.size != actual_size) return 0;
    if (!ed_ct_eq(parsed.sha256, actual_sha256, 32u)) return 0;
    if (opt_expected_pk && !ed_ct_eq(parsed.pubkey, opt_expected_pk, 32u)) return 0;
    return ed25519_verify(parsed.pubkey,
                          (const prov_u8 *)(sidecar_json + parsed.claim_off),
                          (size_t)parsed.claim_len,
                          parsed.sig);
}

#ifdef __cplusplus
}
#endif

#endif /* A7CII_PROVENANCE_SIGN_CORE_H */
