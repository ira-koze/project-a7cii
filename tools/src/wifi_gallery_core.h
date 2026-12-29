/*
 * wifi_gallery_core.h — Wave 36: Direct On-Camera PIN-Gated 5 GHz Wi-Fi Browser
 *                       Gallery & Volatile RAM .cube LUT Uploader (`wifi_gallery_c2_v1`)
 *
 * Pure freestanding integer C core (0 libc, 0 FP/SIMD, 0 ADRP, 0 LSE, 0 NVRAM, 0 NAND).
 * Shared verbatim between:
 *   - `tools/src/wifi_gallery_block.c` (AArch64 Cortex-A53 Level 37 PIC block)
 *   - `tools/tests/test_wifi_gallery_v1.c` (Host x86_64 + WSL2 QEMU AArch64 unit + loopback HTTP tests)
 */
#ifndef WAVE36_WIFI_GALLERY_CORE_H
#define WAVE36_WIFI_GALLERY_CORE_H

typedef unsigned char      wg_u8;
typedef unsigned short     wg_u16;
typedef unsigned int       wg_u32;
typedef unsigned long long wg_u64;
typedef int                wg_i32;
typedef long long          wg_i64;

#define WGAL_MAGIC             0x4C414757u /* 'WGAL' */
#define WGAL_VERSION           1u
#define WGAL_LUT_MAGIC         0x54554C57u /* 'WLUT' */
#define WGAL_DEFAULT_PORT      8088u
#define WGAL_NROWS             6u

/* Menu rows (exclusive dead donor leaf didx=0x0238, LEAF_VA=0x05A23040, aliases 2372..2377) */
#define WGAL_MODE_OFF          0u /* Row 0: Off (instant shutdown, mmap_live==0, wipe PIN) */
#define WGAL_MODE_GALLERY      1u /* Row 1: Start Gallery :8088 (RO SD browse/download)    */
#define WGAL_MODE_GALLERY_LUT  2u /* Row 2: Gallery + LUT Upload (+ POST /api/lut 256 KB)  */
#define WGAL_MODE_ROTATE_PIN   3u /* Row 3: Rotate Session PIN (fresh CSPRNG PIN + logout) */
#define WGAL_MODE_SHOW_PIN_IP  4u /* Row 4: Show PIN / IP (UXMB toast w/ IP:8088 + PIN)    */
#define WGAL_MODE_SELFTEST     5u /* Row 5: Self-Test Loopback (security/parser self-check)*/

/* Security & resource bounds */
#define WGAL_PIN_LEN           6u
#define WGAL_SID_BYTES         16u
#define WGAL_SID_HEX_LEN       32u
#define WGAL_MAX_PIN_FAILS     5u
#define WGAL_LOCKOUT_MS        300000ULL   /* 5 min lockout after 5 wrong PINs */
#define WGAL_MAX_SD_FDS        3u          /* Hard cap on simultaneous open SD handles */
#define WGAL_MAX_LUT_BYTES     262144u     /* 256 KiB exact .cube upload limit */
#define WGAL_MAX_REQ_HDR       4096u
#define WGAL_STREAM_CHUNK      32768u      /* 32 KiB streaming download chunk */
#define WGAL_SO_SNDBUF_TARGET  4194304u    /* 4 MiB preferred TCP send buffer */
#define WGAL_SO_SNDBUF_FALL1   1048576u    /* 1 MiB fallback */
#define WGAL_SO_SNDBUF_FALL2   262144u     /* 256 KiB fallback */
#define WGAL_MAX_SEG_LEN       63u
#define WGAL_MAX_LUT_NAME_LEN  48u
#define WGAL_MAX_LIST_ENTRIES  128u
#define WGAL_POLL_TIMEOUT_MS   50u

/* Error codes (stored in struct wgal_data::err) */
#define WGAL_ERR_NONE          0u
#define WGAL_ERR_ENTROPY       1u
#define WGAL_ERR_SOCKET        2u
#define WGAL_ERR_BIND          3u
#define WGAL_ERR_LISTEN        4u
#define WGAL_ERR_MMAP          5u
#define WGAL_ERR_NO_DLSYM      6u
#define WGAL_ERR_PTHREAD       7u
#define WGAL_ERR_NO_SD         8u
#define WGAL_ERR_FD_LIMIT      9u
#define WGAL_ERR_SELFTEST      10u

/* Auth verification return codes */
#define WGAL_AUTH_OK           0u
#define WGAL_AUTH_BAD          1u
#define WGAL_AUTH_LOCKED       2u
#define WGAL_AUTH_NO_PIN       3u

/* HTTP methods */
#define WGAL_METH_UNKNOWN      0u
#define WGAL_METH_GET          1u
#define WGAL_METH_POST         2u
#define WGAL_METH_HEAD         3u

/* Virtual SD roots */
#define WGAL_ROOT_NONE         0u
#define WGAL_ROOT_DCIM         1u
#define WGAL_ROOT_CLIP         2u

/* =========================================================================
 * Pure-Integer Freestanding Memory & String Primitives (0 libc, 0 FP)
 * ========================================================================= */
#ifndef HOST_TEST
#define WGAL_FN_NOINLINE static __attribute__((noinline, unused))
#else
#define WGAL_FN_NOINLINE static inline
#endif

WGAL_FN_NOINLINE void wgal_zero(void *p, wg_u32 n) {
    wg_u8 *b = (wg_u8 *)p;
    for (wg_u32 i = 0u; i < n; ++i) b[i] = 0u;
}

static inline void wgal_secure_zero(void *p, wg_u32 n) {
    volatile wg_u8 *b = (volatile wg_u8 *)p;
    for (wg_u32 i = 0u; i < n; ++i) b[i] = 0u;
}

WGAL_FN_NOINLINE void wgal_copy(void *dst, const void *src, wg_u32 n) {
    wg_u8 *d = (wg_u8 *)dst;
    const wg_u8 *s = (const wg_u8 *)src;
    for (wg_u32 i = 0u; i < n; ++i) d[i] = s[i];
}

static inline wg_u32 wgal_strlen(const char *s) {
    if (!s) return 0u;
    wg_u32 n = 0u;
    while (s[n] != '\0') n++;
    return n;
}

static inline char wgal_tolower(char c) {
    return (c >= 'A' && c <= 'Z') ? (char)(c + 32) : c;
}

static inline int wgal_is_digit(char c) {
    return (c >= '0' && c <= '9') ? 1 : 0;
}

static inline int wgal_hex_val(char c) {
    if (c >= '0' && c <= '9') return (int)(c - '0');
    if (c >= 'a' && c <= 'f') return (int)(c - 'a' + 10);
    if (c >= 'A' && c <= 'F') return (int)(c - 'A' + 10);
    return -1;
}

static inline wg_u32 wgal_app_ch(char *dst, wg_u32 pos, wg_u32 cap, char c) {
    if (cap == 0u) return 0u;
    if (pos + 1u < cap) {
        dst[pos++] = c;
        dst[pos] = '\0';
    } else {
        dst[cap - 1u] = '\0';
    }
    return pos;
}

WGAL_FN_NOINLINE wg_u32 wgal_app_mem(char *dst, wg_u32 pos, wg_u32 cap, const char *s, wg_u32 slen) {
    if (cap == 0u) return 0u;
    if (!s) {
        if (pos < cap) dst[pos] = '\0';
        return pos;
    }
    for (wg_u32 i = 0u; i < slen && pos + 1u < cap; ++i) {
        dst[pos++] = s[i];
    }
    dst[(pos < cap) ? pos : (cap - 1u)] = '\0';
    return pos;
}

WGAL_FN_NOINLINE wg_u32 wgal_app_str(char *dst, wg_u32 pos, wg_u32 cap, const char *s) {
    if (!s) return wgal_app_mem(dst, pos, cap, "", 0u);
    return wgal_app_mem(dst, pos, cap, s, wgal_strlen(s));
}

WGAL_FN_NOINLINE wg_u32 wgal_app_u64(char *dst, wg_u32 pos, wg_u32 cap, wg_u64 v) {
    char tmp[24];
    wg_u32 k = 0u;
    do {
        tmp[k++] = (char)('0' + (v % 10ULL));
        v /= 10ULL;
    } while (v != 0ULL && k < 24u);
    while (k > 0u) {
        pos = wgal_app_ch(dst, pos, cap, tmp[--k]);
    }
    return pos;
}

static inline wg_u32 wgal_app_u32(char *dst, wg_u32 pos, wg_u32 cap, wg_u32 v) {
    return wgal_app_u64(dst, pos, cap, (wg_u64)v);
}

static inline wg_u32 wgal_app_hex_byte(char *dst, wg_u32 pos, wg_u32 cap, wg_u8 b) {
    static const char hx[16] = {
        '0','1','2','3','4','5','6','7','8','9','a','b','c','d','e','f'
    };
    pos = wgal_app_ch(dst, pos, cap, hx[(b >> 4u) & 0xFu]);
    pos = wgal_app_ch(dst, pos, cap, hx[b & 0xFu]);
    return pos;
}

static inline int wgal_str_eq(const char *a, wg_u32 alen, const char *b) {
    if (!a || !b) return 0;
    wg_u32 blen = wgal_strlen(b);
    if (alen != blen) return 0;
    for (wg_u32 i = 0u; i < alen; ++i) {
        if (a[i] != b[i]) return 0;
    }
    return 1;
}

static inline int wgal_str_ieq(const char *a, wg_u32 alen, const char *b) {
    if (!a || !b) return 0;
    wg_u32 blen = wgal_strlen(b);
    if (alen != blen) return 0;
    for (wg_u32 i = 0u; i < alen; ++i) {
        if (wgal_tolower(a[i]) != wgal_tolower(b[i])) return 0;
    }
    return 1;
}

static inline int wgal_str_istarts(const char *a, wg_u32 alen, const char *pfx) {
    if (!a || !pfx) return 0;
    wg_u32 plen = wgal_strlen(pfx);
    if (alen < plen) return 0;
    for (wg_u32 i = 0u; i < plen; ++i) {
        if (wgal_tolower(a[i]) != wgal_tolower(pfx[i])) return 0;
    }
    return 1;
}

static inline wg_u32 wgal_crc32(const wg_u8 *buf, wg_u32 len) {
    wg_u32 crc = 0xFFFFFFFFu;
    for (wg_u32 i = 0u; i < len; ++i) {
        crc ^= (wg_u32)buf[i];
        for (wg_u32 b = 0u; b < 8u; ++b) {
            wg_u32 mask = (wg_u32)-(wg_i32)(crc & 1u);
            crc = (crc >> 1u) ^ (0xEDB88320u & mask);
        }
    }
    return ~crc;
}

static inline wg_u32 wgal_format_ipv4(wg_u32 ip_be, char out[16]) {
    wg_u32 p = 0u;
    out[0] = '\0';
    p = wgal_app_u32(out, p, 16u, (ip_be >>  0u) & 0xFFu);
    p = wgal_app_ch(out, p, 16u, '.');
    p = wgal_app_u32(out, p, 16u, (ip_be >>  8u) & 0xFFu);
    p = wgal_app_ch(out, p, 16u, '.');
    p = wgal_app_u32(out, p, 16u, (ip_be >> 16u) & 0xFFu);
    p = wgal_app_ch(out, p, 16u, '.');
    p = wgal_app_u32(out, p, 16u, (ip_be >> 24u) & 0xFFu);
    return p;
}

static inline wg_u32 wgal_format_pin_toast(const char *ip, wg_u16 port,
                                           const char *pin, int show_ip, char out[48]) {
    wg_u32 p = 0u;
    out[0] = '\0';
    if (show_ip && ip && ip[0] != '\0') {
        p = wgal_app_str(out, p, 48u, ip);
        p = wgal_app_ch(out, p, 48u, ':');
        p = wgal_app_u32(out, p, 48u, (wg_u32)port);
    } else {
        p = wgal_app_str(out, p, 48u, "WIFI GALLERY :");
        p = wgal_app_u32(out, p, 48u, (wg_u32)port);
    }
    p = wgal_app_str(out, p, 48u, " \xc2\xb7 PIN ");
    p = wgal_app_str(out, p, 48u, (pin && pin[0] != '\0') ? pin : "------");
    return p;
}

/* =========================================================================
 * Cryptographic PIN Generation, Constant-Time Comparison & Lockout State
 * ========================================================================= */
static inline int wgal_ct_eq(const char *a, wg_u32 alen, const char *b, wg_u32 blen) {
    if (!a || !b || blen == 0u) return 0;
    volatile wg_u32 diff = alen ^ blen;
    for (wg_u32 i = 0u; i < blen; ++i) {
        wg_u8 ca = (i < alen) ? (wg_u8)a[i] : 0u;
        wg_u8 cb = (wg_u8)b[i];
        diff |= (wg_u32)(ca ^ cb);
    }
    return (diff == 0u) ? 1 : 0;
}

/* Rejection-sampled unbiased 6-digit PIN from CSPRNG bytes (fails closed if all-zero!) */
static inline int wgal_gen_pin_from_entropy(const wg_u8 *ent, wg_u32 ent_len, char out_pin[7]) {
    if (!ent || !out_pin || ent_len < 8u) return 0;
    wg_u8 nz = 0u;
    for (wg_u32 i = 0u; i < ent_len; ++i) nz |= ent[i];
    if (nz == 0u) return 0; /* Fail closed on dead/zero entropy source */

    wg_u32 chosen = 0u;
    int ok = 0;
    for (wg_u32 off = 0u; off + 4u <= ent_len; off += 4u) {
        wg_u32 w = ((wg_u32)ent[off + 0u]) |
                   ((wg_u32)ent[off + 1u] << 8u) |
                   ((wg_u32)ent[off + 2u] << 16u) |
                   ((wg_u32)ent[off + 3u] << 24u);
        /* 4294000000 is an exact multiple of 1,000,000 -> zero modulo bias */
        if (w < 4294000000u) {
            chosen = w % 1000000u;
            ok = 1;
            break;
        }
    }
    if (!ok) {
        wg_u32 acc = wgal_crc32(ent, ent_len);
        chosen = acc % 1000000u;
    }
    for (wg_i32 k = 5; k >= 0; --k) {
        out_pin[k] = (char)('0' + (chosen % 10u));
        chosen /= 10u;
    }
    out_pin[6] = '\0';
    return 1;
}

static inline int wgal_gen_sid_from_entropy(const wg_u8 ent[WGAL_SID_BYTES], char out_hex[33]) {
    if (!ent || !out_hex) return 0;
    wg_u8 nz = 0u;
    for (wg_u32 i = 0u; i < WGAL_SID_BYTES; ++i) nz |= ent[i];
    if (nz == 0u) return 0;
    wg_u32 pos = 0u;
    out_hex[0] = '\0';
    for (wg_u32 i = 0u; i < WGAL_SID_BYTES; ++i) {
        pos = wgal_app_hex_byte(out_hex, pos, 33u, ent[i]);
    }
    return (pos == WGAL_SID_HEX_LEN) ? 1 : 0;
}

struct wgal_auth_state {
    char   pin[8];
    char   sid[36];
    wg_u8  pin_valid;
    wg_u8  sid_valid;
    wg_u16 pad0;
    wg_u32 fail_count;
    wg_u32 locked_out;
    wg_u32 auth_ok_cnt;
    wg_u32 auth_fail_cnt;
    wg_u32 lockout_hits;
    wg_u32 pin_rotations;
    wg_u64 lockout_until_ms;
};

static inline void wgal_auth_wipe(struct wgal_auth_state *st) {
    if (!st) return;
    wgal_secure_zero(st->pin, sizeof(st->pin));
    wgal_secure_zero(st->sid, sizeof(st->sid));
    st->pin_valid = 0u;
    st->sid_valid = 0u;
    st->fail_count = 0u;
    st->locked_out = 0u;
    st->lockout_until_ms = 0ULL;
}

static inline int wgal_auth_rotate_pin(struct wgal_auth_state *st, const wg_u8 *ent, wg_u32 ent_len) {
    if (!st) return 0;
    char next_pin[7];
    if (!wgal_gen_pin_from_entropy(ent, ent_len, next_pin)) return 0;
    wgal_secure_zero(st->sid, sizeof(st->sid));
    st->sid_valid = 0u;
    wgal_copy(st->pin, next_pin, 7u);
    wgal_secure_zero(next_pin, sizeof(next_pin));
    st->pin_valid = 1u;
    st->fail_count = 0u;
    st->locked_out = 0u;
    st->lockout_until_ms = 0ULL;
    st->pin_rotations++;
    return 1;
}

static inline wg_u32 wgal_auth_verify_pin(struct wgal_auth_state *st,
                                          const char *cand, wg_u32 cand_len,
                                          wg_u64 now_ms, const wg_u8 *sid_ent16,
                                          int force_new_sid) {
    if (!st || !st->pin_valid) return WGAL_AUTH_NO_PIN;
    if (st->locked_out) {
        if (now_ms < st->lockout_until_ms) {
            st->lockout_hits++;
            return WGAL_AUTH_LOCKED;
        }
        st->locked_out = 0u;
        st->fail_count = 0u;
        st->lockout_until_ms = 0ULL;
    }

    int all_digits = (cand && cand_len == WGAL_PIN_LEN) ? 1 : 0;
    for (wg_u32 i = 0u; i < WGAL_PIN_LEN; ++i) {
        char ch = (cand && i < cand_len) ? cand[i] : '\0';
        all_digits &= wgal_is_digit(ch);
    }
    int eq = wgal_ct_eq(cand ? cand : "", cand_len, st->pin, WGAL_PIN_LEN);
    if (!eq || !all_digits) {
        st->auth_fail_cnt++;
        st->fail_count++;
        if (st->fail_count >= WGAL_MAX_PIN_FAILS) {
            st->locked_out = 1u;
            st->lockout_until_ms = now_ms + WGAL_LOCKOUT_MS;
            st->lockout_hits++;
            return WGAL_AUTH_LOCKED;
        }
        return WGAL_AUTH_BAD;
    }

    st->fail_count = 0u;
    st->auth_ok_cnt++;
    if (sid_ent16 && (force_new_sid || !st->sid_valid)) {
        if (wgal_gen_sid_from_entropy(sid_ent16, st->sid)) {
            st->sid_valid = 1u;
        }
    }
    return WGAL_AUTH_OK;
}

static inline int wgal_auth_verify_cookie(const struct wgal_auth_state *st,
                                          const char *cookie_hdr, wg_u32 cookie_len,
                                          wg_u64 now_ms) {
    if (!st || !st->pin_valid || !st->sid_valid || !cookie_hdr || cookie_len == 0u) return 0;
    if (st->locked_out && now_ms < st->lockout_until_ms) return 0;
    wg_u32 i = 0u;
    while (i < cookie_len) {
        while (i < cookie_len && (cookie_hdr[i] == ' ' || cookie_hdr[i] == '\t' || cookie_hdr[i] == ';')) i++;
        wg_u32 start = i;
        while (i < cookie_len && cookie_hdr[i] != ';') i++;
        wg_u32 end = i;
        while (end > start && (cookie_hdr[end - 1u] == ' ' || cookie_hdr[end - 1u] == '\t')) end--;
        wg_u32 seg_len = end - start;
        if (seg_len > 9u && wgal_str_eq(cookie_hdr + start, 9u, "wgal_sid=")) {
            const char *val = cookie_hdr + start + 9u;
            wg_u32 vlen = seg_len - 9u;
            if (wgal_ct_eq(val, vlen, st->sid, WGAL_SID_HEX_LEN)) return 1;
        }
    }
    return 0;
}

/* =========================================================================
 * Strict Path Traversal, Symlink, Control-Char & Extension Allowlists
 * ========================================================================= */
static inline int wgal_percent_decode_strict(const char *src, wg_u32 slen, char *dst, wg_u32 cap) {
    if (!src || !dst || cap == 0u) return 0;
    wg_u32 pos = 0u;
    for (wg_u32 i = 0u; i < slen; ++i) {
        wg_u8 ch = (wg_u8)src[i];
        if (ch == '%') {
            if (i + 2u >= slen) return 0;
            int hi = wgal_hex_val(src[i + 1u]);
            int lo = wgal_hex_val(src[i + 2u]);
            if (hi < 0 || lo < 0) return 0;
            ch = (wg_u8)((hi << 4) | lo);
            i += 2u;
        }
        /* Reject NUL, control chars, DEL, non-ASCII, slash, backslash right away */
        if (ch < 0x20u || ch >= 0x7Fu || ch == '/' || ch == '\\') return 0;
        if (pos + 1u >= cap) return 0;
        dst[pos++] = (char)ch;
    }
    dst[pos] = '\0';
    return 1;
}

static inline int wgal_valid_segment(const char *s) {
    if (!s || s[0] == '\0') return 0;
    if (s[0] == '.') return 0; /* blocks ".", "..", and hidden dotfiles */
    wg_u32 len = 0u;
    char prev = '\0';
    while (s[len] != '\0') {
        char c = s[len];
        if (len >= WGAL_MAX_SEG_LEN) return 0;
        int ok = ((c >= 'A' && c <= 'Z') ||
                  (c >= 'a' && c <= 'z') ||
                  (c >= '0' && c <= '9') ||
                  c == '_' || c == '-' || c == '.');
        if (!ok) return 0;
        if (c == '.' && prev == '.') return 0; /* blocks any ".." anywhere */
        prev = c;
        len++;
    }
    if (prev == '.') return 0; /* blocks trailing dot */
    return 1;
}

static inline int wgal_has_ext_ci(const char *name, const char *ext) {
    wg_u32 nl = wgal_strlen(name);
    wg_u32 el = wgal_strlen(ext);
    if (nl <= el) return 0;
    return wgal_str_ieq(name + (nl - el), el, ext);
}

static inline int wgal_allowed_media_ext(const char *name) {
    if (!wgal_valid_segment(name)) return 0;
    if (wgal_has_ext_ci(name, ".jpg"))  return 1;
    if (wgal_has_ext_ci(name, ".jpeg")) return 1;
    if (wgal_has_ext_ci(name, ".arw"))  return 1;
    if (wgal_has_ext_ci(name, ".hif"))  return 1;
    if (wgal_has_ext_ci(name, ".dng"))  return 1;
    if (wgal_has_ext_ci(name, ".mp4"))  return 1;
    if (wgal_has_ext_ci(name, ".mov"))  return 1;
    if (wgal_has_ext_ci(name, ".mlv"))  return 1;
    if (wgal_has_ext_ci(name, ".xml"))  return 1;
    return 0;
}

static inline int wgal_is_inline_media(const char *name) {
    if (wgal_has_ext_ci(name, ".jpg") || wgal_has_ext_ci(name, ".jpeg")) return 1;
    if (wgal_has_ext_ci(name, ".hif")) return 1;
    if (wgal_has_ext_ci(name, ".mp4")) return 1;
    if (wgal_has_ext_ci(name, ".mov")) return 1;
    return 0; /* .xml, .arw, .dng, .mlv ALWAYS served as attachment */
}

static inline const char *wgal_mime_for_name(const char *name) {
    if (wgal_has_ext_ci(name, ".jpg") || wgal_has_ext_ci(name, ".jpeg")) return "image/jpeg";
    if (wgal_has_ext_ci(name, ".hif")) return "image/heif";
    if (wgal_has_ext_ci(name, ".mp4")) return "video/mp4";
    if (wgal_has_ext_ci(name, ".mov")) return "video/quicktime";
    return "application/octet-stream"; /* .xml/.arw/.dng/.mlv non-executable! */
}

static inline int wgal_valid_lut_name(const char *name) {
    if (!wgal_valid_segment(name)) return 0;
    if (wgal_strlen(name) > WGAL_MAX_LUT_NAME_LEN) return 0;
    return wgal_has_ext_ci(name, ".cube");
}

/* Strict 0-NAND Ver. 2.01 removable-SD-only drive validation (MBR /dev/mmcaa..mmccd + /dev/mmca..mmcc + /dev/mssdadp0..1; 0 NAND!) */
static inline int wgal_fsys_is_removable_dev(const char *dev) {
    if (!dev) return 0;
    static const char p_rm[]  = "/nondev/rm";
    static const char p_mmc[] = "/dev/mmc";
    static const char p_msd[] = "/dev/mssdadp";
    int ok_rm = 1;
    for (wg_u32 i = 0u; i < 10u; ++i) { if (dev[i] != p_rm[i]) { ok_rm = 0; break; } }
    if (ok_rm && dev[10] >= '0' && dev[10] <= '3' && dev[11] == '\0') return 1;
    int ok_mmc = 1;
    for (wg_u32 i = 0u; i < 8u; ++i) { if (dev[i] != p_mmc[i]) { ok_mmc = 0; break; } }
    if (ok_mmc && (dev[8] == 'a' || dev[8] == 'b' || dev[8] == 'c')) {
        if (dev[9] == '\0') return 1;
        if (dev[9] >= 'a' && dev[9] <= 'd' && dev[10] == '\0') return 1;
    }
    int ok_msd = 1;
    for (wg_u32 i = 0u; i < 12u; ++i) { if (dev[i] != p_msd[i]) { ok_msd = 0; break; } }
    if (ok_msd && (dev[12] == '0' || dev[12] == '1') && dev[13] == '\0') return 1;
    return 0;
}

static inline char wgal_fsys_validate_one(int raw_r, wg_u32 mount_mask, int have_mask) {
    int r = raw_r;
    if (r >= 'a' && r <= 'z') r -= 32;
    if (r >= 'A' && r <= 'Z') {
        wg_u32 bit = 1u << (wg_u32)(r - 'A');
        if (!have_mask || (mount_mask & bit) != 0u) return (char)r;
    }
    return '\0';
}

static inline char wgal_fsys_validate_drive(int ra, int rb, wg_u32 mount_mask, int have_mask) {
    int cands[2];
    cands[0] = ra;
    cands[1] = rb;
    for (wg_u32 i = 0u; i < 2u; ++i) {
        int r = cands[i];
        if (r >= 'a' && r <= 'z') r -= 32;
        if (r >= 'A' && r <= 'Z') {
            wg_u32 bit = 1u << (wg_u32)(r - 'A');
            if (!have_mask || (mount_mask & bit) != 0u) {
                return (char)r;
            }
        }
    }
    return '\0'; /* FAIL CLOSED: never touch NAND or default drive! */
}

/* =========================================================================
 * XSS-Safe JSON & HTML Escaping
 * ========================================================================= */
WGAL_FN_NOINLINE wg_u32 wgal_json_append_escaped(char *dst, wg_u32 pos, wg_u32 cap, const char *s) {
    if (!s) return pos;
    for (wg_u32 i = 0u; s[i] != '\0'; ++i) {
        wg_u8 c = (wg_u8)s[i];
        if (c == '"')       pos = wgal_app_str(dst, pos, cap, "\\\"");
        else if (c == '\\') pos = wgal_app_str(dst, pos, cap, "\\\\");
        else if (c == '<')  pos = wgal_app_str(dst, pos, cap, "\\u003c");
        else if (c == '>')  pos = wgal_app_str(dst, pos, cap, "\\u003e");
        else if (c == '&')  pos = wgal_app_str(dst, pos, cap, "\\u0026");
        else if (c == '\n') pos = wgal_app_str(dst, pos, cap, "\\n");
        else if (c == '\r') pos = wgal_app_str(dst, pos, cap, "\\r");
        else if (c == '\t') pos = wgal_app_str(dst, pos, cap, "\\t");
        else if (c < 0x20u || c >= 0x7Fu) {
            pos = wgal_app_str(dst, pos, cap, "\\u00");
            pos = wgal_app_hex_byte(dst, pos, cap, c);
        } else {
            pos = wgal_app_ch(dst, pos, cap, (char)c);
        }
    }
    return pos;
}

static inline wg_u32 wgal_html_append_escaped(char *dst, wg_u32 pos, wg_u32 cap, const char *s) {
    if (!s) return pos;
    for (wg_u32 i = 0u; s[i] != '\0'; ++i) {
        char c = s[i];
        if (c == '&')       pos = wgal_app_str(dst, pos, cap, "&amp;");
        else if (c == '<')  pos = wgal_app_str(dst, pos, cap, "&lt;");
        else if (c == '>')  pos = wgal_app_str(dst, pos, cap, "&gt;");
        else if (c == '"')  pos = wgal_app_str(dst, pos, cap, "&quot;");
        else if (c == '\'') pos = wgal_app_str(dst, pos, cap, "&#39;");
        else if ((wg_u8)c >= 0x20u && (wg_u8)c < 0x7Fu) pos = wgal_app_ch(dst, pos, cap, c);
    }
    return pos;
}

/* =========================================================================
 * Pure-Integer Adobe .cube 3D LUT Header & Triplet Validator (0 FP-arith!)
 * ========================================================================= */
struct wgal_cube_info {
    wg_u32 lut_3d_size;
    wg_u32 triplet_count;
    wg_u32 crc32;
    char   title[48];
};

static inline int wgal_parse_fixed_float(const char *s, wg_u32 *io_pos, wg_u32 len) {
    wg_u32 p = *io_pos;
    while (p < len && (s[p] == ' ' || s[p] == '\t')) p++;
    if (p >= len) return 0;
    if (s[p] == '+' || s[p] == '-') p++;
    wg_u32 int_digits = 0u, frac_digits = 0u;
    wg_u32 int_val = 0u;
    while (p < len && wgal_is_digit(s[p])) {
        if (int_val < 1000u) int_val = int_val * 10u + (wg_u32)(s[p] - '0');
        int_digits++;
        p++;
    }
    if (p < len && s[p] == '.') {
        p++;
        while (p < len && wgal_is_digit(s[p])) {
            frac_digits++;
            p++;
        }
    }
    if (int_digits == 0u && frac_digits == 0u) return 0;
    if (p < len && (s[p] == 'e' || s[p] == 'E')) {
        p++;
        if (p < len && (s[p] == '+' || s[p] == '-')) p++;
        wg_u32 exp_d = 0u;
        while (p < len && wgal_is_digit(s[p])) { exp_d++; p++; }
        if (exp_d == 0u) return 0;
    }
    if (int_val > 100u) return 0;
    if (p < len && s[p] != ' ' && s[p] != '\t' && s[p] != '\r' && s[p] != '\n') return 0;
    *io_pos = p;
    return 1;
}

static inline int wgal_validate_cube_lut(const wg_u8 *buf, wg_u32 len, struct wgal_cube_info *out) {
    if (!buf || !out || len < 16u || len > WGAL_MAX_LUT_BYTES) return 0;
    wgal_zero(out, (wg_u32)sizeof(*out));

    for (wg_u32 i = 0u; i < len; ++i) {
        wg_u8 b = buf[i];
        if (b == 0u) return 0;
        if (b < 0x20u && b != '\n' && b != '\r' && b != '\t') return 0;
        if (b >= 0x7Fu) return 0;
    }

    wg_u32 lut_n = 0u;
    wg_u32 triplets = 0u;
    wg_u32 pos = 0u;
    while (pos < len) {
        wg_u32 line_s = pos;
        while (pos < len && buf[pos] != '\n') pos++;
        wg_u32 line_e = pos;
        if (pos < len && buf[pos] == '\n') pos++;
        while (line_e > line_s && (buf[line_e - 1u] == '\r' || buf[line_e - 1u] == ' ' || buf[line_e - 1u] == '\t')) {
            line_e--;
        }
        while (line_s < line_e && (buf[line_s] == ' ' || buf[line_s] == '\t')) line_s++;
        if (line_s >= line_e) continue;

        const char *ln = (const char *)(buf + line_s);
        wg_u32 ll = line_e - line_s;
        if (ln[0] == '#') continue;

        if (wgal_str_istarts(ln, ll, "TITLE")) {
            wg_u32 k = 5u;
            while (k < ll && (ln[k] == ' ' || ln[k] == '\t')) k++;
            if (k < ll && ln[k] == '"') {
                k++;
                wg_u32 tp = 0u;
                while (k < ll && ln[k] != '"' && tp + 1u < sizeof(out->title)) {
                    out->title[tp++] = ln[k++];
                }
                out->title[tp] = '\0';
            }
            continue;
        }
        if (wgal_str_istarts(ln, ll, "LUT_3D_SIZE")) {
            if (lut_n != 0u) return 0;
            wg_u32 k = 11u;
            while (k < ll && (ln[k] == ' ' || ln[k] == '\t')) k++;
            if (k >= ll || !wgal_is_digit(ln[k])) return 0;
            wg_u32 val = 0u;
            while (k < ll && wgal_is_digit(ln[k])) {
                val = val * 10u + (wg_u32)(ln[k] - '0');
                if (val > 65u) return 0;
                k++;
            }
            if (k != ll || val < 2u || val > 65u) return 0;
            lut_n = val;
            continue;
        }
        if (wgal_str_istarts(ln, ll, "LUT_1D_SIZE")) return 0;
        if (wgal_str_istarts(ln, ll, "DOMAIN_MIN") || wgal_str_istarts(ln, ll, "DOMAIN_MAX")) {
            wg_u32 k = 10u;
            if (!wgal_parse_fixed_float(ln, &k, ll)) return 0;
            if (!wgal_parse_fixed_float(ln, &k, ll)) return 0;
            if (!wgal_parse_fixed_float(ln, &k, ll)) return 0;
            if (k != ll) return 0;
            continue;
        }

        wg_u32 k = 0u;
        if (!wgal_parse_fixed_float(ln, &k, ll)) return 0;
        if (!wgal_parse_fixed_float(ln, &k, ll)) return 0;
        if (!wgal_parse_fixed_float(ln, &k, ll)) return 0;
        if (k != ll) return 0;
        triplets++;
        if (triplets > 65u * 65u * 65u) return 0;
    }

    if (lut_n < 2u || lut_n > 65u) return 0;
    wg_u32 expected = lut_n * lut_n * lut_n;
    if (triplets != expected) return 0;

    out->lut_3d_size   = lut_n;
    out->triplet_count = triplets;
    out->crc32         = wgal_crc32(buf, len);
    return 1;
}

/* =========================================================================
 * HTTP/1.1 Request Header Parser & Query Extraction (Zero Request Smuggling)
 * ========================================================================= */
struct wgal_http_req {
    wg_u32 method;
    wg_u32 hdr_len;
    wg_u32 content_len;
    wg_u8  has_content_len;
    wg_u8  has_pin_hdr;
    wg_u8  has_cookie;
    wg_u8  has_range;
    wg_u8  has_origin;
    wg_u8  bad_origin;
    wg_u8  has_lut_name;
    wg_u8  pad0;
    wg_u64 range_start;
    wg_u64 range_end; /* 0xFFFFFFFFFFFFFFFFULL = open-ended */
    char   path[128];
    char   query[256];
    char   host[96];
    char   pin_hdr[16];
    char   cookie[192];
    char   lut_name[64];
};

static inline int wgal_parse_u64_strict(const char *s, wg_u32 len, wg_u64 *out) {
    if (!s || len == 0u || !out) return 0;
    wg_u64 v = 0ULL;
    for (wg_u32 i = 0u; i < len; ++i) {
        if (!wgal_is_digit(s[i])) return 0;
        wg_u64 d = (wg_u64)(s[i] - '0');
        if (v > (0xFFFFFFFFFFFFFFFFULL - d) / 10ULL) return 0;
        v = v * 10ULL + d;
    }
    *out = v;
    return 1;
}

static inline int wgal_origin_matches_host(const char *orig, wg_u32 olen, const char *host) {
    if (!orig || !host || host[0] == '\0') return 0;
    wg_u32 p = 0u;
    if (wgal_str_istarts(orig, olen, "http://")) p = 7u;
    else if (wgal_str_istarts(orig, olen, "https://")) p = 8u;
    else return 0;
    wg_u32 hstart = p;
    while (p < olen && orig[p] != '/' && orig[p] != '?' && orig[p] != '#') p++;
    if (p != olen) return 0;
    return wgal_str_ieq(orig + hstart, p - hstart, host);
}

/* Returns: 0 = incomplete headers, >0 = parsed OK, -1 = malformed (400), -2 = too large (413/431) */
static inline int wgal_parse_http_req(const wg_u8 *buf, wg_u32 len, struct wgal_http_req *req) {
    if (!buf || !req) return -1;
    wg_u32 hdr_end = 0u;
    int found = 0;
    for (wg_u32 i = 0u; i + 3u < len && i < WGAL_MAX_REQ_HDR; ++i) {
        if (buf[i] == '\r' && buf[i + 1u] == '\n' && buf[i + 2u] == '\r' && buf[i + 3u] == '\n') {
            hdr_end = i + 4u;
            found = 1;
            break;
        }
    }
    if (!found) {
        return (len >= WGAL_MAX_REQ_HDR) ? -2 : 0;
    }

    wgal_zero(req, (wg_u32)sizeof(*req));
    req->hdr_len = hdr_end;
    req->range_end = 0xFFFFFFFFFFFFFFFFULL;

    for (wg_u32 i = 0u; i < hdr_end; ++i) {
        if (buf[i] == 0u) return -1;
    }

    wg_u32 pos = 0u;
    wg_u32 rl_end = 0u;
    while (rl_end + 1u < hdr_end && !(buf[rl_end] == '\r' && buf[rl_end + 1u] == '\n')) rl_end++;
    if (rl_end + 1u >= hdr_end) return -1;

    const char *rl = (const char *)buf;
    wg_u32 sp1 = 0u;
    while (sp1 < rl_end && rl[sp1] != ' ') sp1++;
    if (sp1 == 0u || sp1 >= rl_end) return -1;
    if (wgal_str_eq(rl, sp1, "GET"))       req->method = WGAL_METH_GET;
    else if (wgal_str_eq(rl, sp1, "POST")) req->method = WGAL_METH_POST;
    else if (wgal_str_eq(rl, sp1, "HEAD")) req->method = WGAL_METH_HEAD;
    else return -1;

    wg_u32 t_start = sp1 + 1u;
    wg_u32 sp2 = t_start;
    while (sp2 < rl_end && rl[sp2] != ' ') sp2++;
    if (sp2 <= t_start || sp2 >= rl_end) return -1;

    const char *ver = rl + sp2 + 1u;
    wg_u32 vlen = rl_end - (sp2 + 1u);
    if (!wgal_str_eq(ver, vlen, "HTTP/1.1") && !wgal_str_eq(ver, vlen, "HTTP/1.0")) return -1;

    const char *tgt = rl + t_start;
    wg_u32 tlen = sp2 - t_start;
    if (tgt[0] != '/') return -1;
    for (wg_u32 i = 0u; i < tlen; ++i) {
        if ((wg_u8)tgt[i] < 0x20u || (wg_u8)tgt[i] >= 0x7Fu) return -1;
    }

    wg_u32 qmark = tlen;
    for (wg_u32 i = 0u; i < tlen; ++i) {
        if (tgt[i] == '?') { qmark = i; break; }
    }
    if (qmark >= sizeof(req->path)) return -1;
    wgal_copy(req->path, tgt, qmark);
    req->path[qmark] = '\0';
    if (qmark < tlen) {
        wg_u32 qlen = tlen - (qmark + 1u);
        if (qlen >= sizeof(req->query)) return -1;
        wgal_copy(req->query, tgt + qmark + 1u, qlen);
        req->query[qlen] = '\0';
    }

    char origin_buf[128];
    wg_u32 origin_len = 0u;
    pos = rl_end + 2u;
    while (pos + 2u < hdr_end) {
        wg_u32 le = pos;
        while (le + 1u < hdr_end && !(buf[le] == '\r' && buf[le + 1u] == '\n')) le++;
        if (le == pos) break;
        const char *hl = (const char *)(buf + pos);
        wg_u32 hlen = le - pos;
        wg_u32 colon = 0u;
        while (colon < hlen && hl[colon] != ':') colon++;
        if (colon == 0u || colon >= hlen) return -1;

        wg_u32 vs = colon + 1u;
        while (vs < hlen && (hl[vs] == ' ' || hl[vs] == '\t')) vs++;
        wg_u32 ve = hlen;
        while (ve > vs && (hl[ve - 1u] == ' ' || hl[ve - 1u] == '\t')) ve--;
        const char *val = hl + vs;
        wg_u32 v_len = ve - vs;

        if (wgal_str_ieq(hl, colon, "Transfer-Encoding")) {
            return -1;
        } else if (wgal_str_ieq(hl, colon, "Content-Length")) {
            if (req->has_content_len) return -1;
            wg_u64 cl = 0ULL;
            if (!wgal_parse_u64_strict(val, v_len, &cl)) return -1;
            if (cl > (wg_u64)WGAL_MAX_LUT_BYTES) return -2;
            req->content_len = (wg_u32)cl;
            req->has_content_len = 1u;
        } else if (wgal_str_ieq(hl, colon, "X-Gallery-Pin")) {
            wg_u32 cp = (v_len < sizeof(req->pin_hdr) - 1u) ? v_len : (wg_u32)(sizeof(req->pin_hdr) - 1u);
            wgal_copy(req->pin_hdr, val, cp);
            req->pin_hdr[cp] = '\0';
            req->has_pin_hdr = 1u;
        } else if (wgal_str_ieq(hl, colon, "Cookie")) {
            wg_u32 cp = (v_len < sizeof(req->cookie) - 1u) ? v_len : (wg_u32)(sizeof(req->cookie) - 1u);
            wgal_copy(req->cookie, val, cp);
            req->cookie[cp] = '\0';
            req->has_cookie = 1u;
        } else if (wgal_str_ieq(hl, colon, "Host")) {
            wg_u32 cp = (v_len < sizeof(req->host) - 1u) ? v_len : (wg_u32)(sizeof(req->host) - 1u);
            wgal_copy(req->host, val, cp);
            req->host[cp] = '\0';
        } else if (wgal_str_ieq(hl, colon, "Origin")) {
            wg_u32 cp = (v_len < sizeof(origin_buf) - 1u) ? v_len : (wg_u32)(sizeof(origin_buf) - 1u);
            wgal_copy(origin_buf, val, cp);
            origin_buf[cp] = '\0';
            origin_len = cp;
            req->has_origin = 1u;
        } else if (wgal_str_ieq(hl, colon, "X-Lut-Name")) {
            wg_u32 cp = (v_len < sizeof(req->lut_name) - 1u) ? v_len : (wg_u32)(sizeof(req->lut_name) - 1u);
            wgal_copy(req->lut_name, val, cp);
            req->lut_name[cp] = '\0';
            req->has_lut_name = 1u;
        } else if (wgal_str_ieq(hl, colon, "Range")) {
            if (wgal_str_istarts(val, v_len, "bytes=")) {
                const char *rp = val + 6u;
                wg_u32 rl2 = v_len - 6u;
                wg_u32 dash = 0u;
                while (dash < rl2 && rp[dash] != '-') dash++;
                if (dash > 0u && dash < rl2) {
                    wg_u64 rs = 0ULL, re = 0xFFFFFFFFFFFFFFFFULL;
                    if (wgal_parse_u64_strict(rp, dash, &rs)) {
                        if (dash + 1u == rl2) {
                            req->range_start = rs;
                            req->range_end = 0xFFFFFFFFFFFFFFFFULL;
                            req->has_range = 1u;
                        } else if (wgal_parse_u64_strict(rp + dash + 1u, rl2 - (dash + 1u), &re) && re >= rs) {
                            req->range_start = rs;
                            req->range_end = re;
                            req->has_range = 1u;
                        }
                    }
                }
            }
        }
        pos = le + 2u;
    }

    if (req->has_origin && !wgal_origin_matches_host(origin_buf, origin_len, req->host)) {
        req->bad_origin = 1u;
    }
    return 1;
}

/* Extracts strict percent-decoded query parameter `key` into `dst`.
 * Returns: 1 if present & valid, 0 if absent, -1 if invalid percent-encoding/forbidden char. */
static inline int wgal_query_param(const char *query, const char *key, char *dst, wg_u32 cap) {
    if (!query || !key || !dst || cap == 0u) return 0;
    dst[0] = '\0';
    wg_u32 qlen = wgal_strlen(query);
    wg_u32 i = 0u;
    while (i < qlen) {
        wg_u32 s = i;
        while (i < qlen && query[i] != '&') i++;
        wg_u32 e = i;
        if (i < qlen && query[i] == '&') i++;
        wg_u32 eq = s;
        while (eq < e && query[eq] != '=') eq++;
        if (eq < e && wgal_str_eq(query + s, eq - s, key)) {
            if (!wgal_percent_decode_strict(query + eq + 1u, e - (eq + 1u), dst, cap)) {
                dst[0] = '\0';
                return -1;
            }
            return 1;
        }
    }
    return 0;
}

/* Extract pin from POST /api/auth body: accepts `pin=123456` or `{"pin":"123456"}` */
static inline int wgal_extract_pin_from_body(const char *body, wg_u32 blen, char out_pin[16]) {
    if (!body || blen == 0u || blen > 256u) return 0;
    out_pin[0] = '\0';
    if (blen >= 4u && wgal_str_istarts(body, blen, "pin=")) {
        wg_u32 n = 0u;
        for (wg_u32 i = 4u; i < blen && body[i] != '&' && body[i] != '\r' && body[i] != '\n' && n < 15u; ++i) {
            out_pin[n++] = body[i];
        }
        out_pin[n] = '\0';
        return (n > 0u) ? 1 : 0;
    }
    for (wg_u32 i = 0u; i + 5u < blen; ++i) {
        if (body[i] == '"' && body[i + 1u] == 'p' && body[i + 2u] == 'i' &&
            body[i + 3u] == 'n' && body[i + 4u] == '"') {
            wg_u32 k = i + 5u;
            while (k < blen && (body[k] == ' ' || body[k] == '\t' || body[k] == ':')) k++;
            if (k < blen && body[k] == '"') {
                k++;
                wg_u32 n = 0u;
                while (k < blen && body[k] != '"' && n < 15u) out_pin[n++] = body[k++];
                out_pin[n] = '\0';
                return (n > 0u) ? 1 : 0;
            }
        }
    }
    return 0;
}

/* Built-in pure-C security & parser self-test (called on Row 5 and Host/QEMU tests) */
static inline int wgal_run_core_selftest(void) {
    wg_u8 z[16];
    wgal_zero(z, sizeof(z));
    char pin[7];
    if (wgal_gen_pin_from_entropy(z, sizeof(z), pin) != 0) return 0;
    static const wg_u8 ent[16] = {
        0x39, 0x05, 0x12, 0x00, 0xAA, 0xBB, 0xCC, 0xDD,
        0x11, 0x22, 0x33, 0x44, 0x55, 0x66, 0x77, 0x88
    };
    if (!wgal_gen_pin_from_entropy(ent, sizeof(ent), pin)) return 0;

    struct wgal_auth_state st;
    wgal_zero(&st, (wg_u32)sizeof(st));
    if (!wgal_auth_rotate_pin(&st, ent, sizeof(ent))) return 0;
    for (wg_u32 k = 0u; k < 4u; ++k) {
        if (wgal_auth_verify_pin(&st, "000000", 6u, 1000ULL, ent, 1) != WGAL_AUTH_BAD) return 0;
    }
    if (wgal_auth_verify_pin(&st, "000000", 6u, 1000ULL, ent, 1) != WGAL_AUTH_LOCKED) return 0;
    if (wgal_auth_verify_pin(&st, st.pin, 6u, 2000ULL, ent, 1) != WGAL_AUTH_LOCKED) return 0;
    if (!wgal_auth_rotate_pin(&st, ent, sizeof(ent))) return 0;
    if (wgal_auth_verify_pin(&st, st.pin, 6u, 3000ULL, ent, 1) != WGAL_AUTH_OK) return 0;
    char ck[48];
    wg_u32 cp = wgal_app_str(ck, 0u, sizeof(ck), "wgal_sid=");
    cp = wgal_app_str(ck, cp, sizeof(ck), st.sid);
    if (!wgal_auth_verify_cookie(&st, ck, cp, 3000ULL)) return 0;

    if (wgal_valid_segment("..")) return 0;
    if (wgal_valid_segment("../etc")) return 0;
    if (wgal_valid_segment("a/b")) return 0;
    if (wgal_valid_segment("a\\b")) return 0;
    if (wgal_valid_segment(".hidden")) return 0;
    if (wgal_valid_segment("foo..bar.jpg")) return 0;
    if (!wgal_valid_segment("DSC00001.ARW")) return 0;
    if (!wgal_allowed_media_ext("DSC00001.JPG")) return 0;
    if (wgal_allowed_media_ext("libJit.so")) return 0;

    static const char mini_cube[] =
        "TITLE \"Test\"\nLUT_3D_SIZE 2\n"
        "0 0 0\n1 0 0\n0 1 0\n1 1 0\n0 0 1\n1 0 1\n0 1 1\n1 1 1\n";
    struct wgal_cube_info ci;
    if (!wgal_validate_cube_lut((const wg_u8 *)mini_cube, wgal_strlen(mini_cube), &ci)) return 0;
    if (ci.lut_3d_size != 2u || ci.triplet_count != 8u) return 0;

    char esc[64];
    esc[0] = '\0';
    (void)wgal_json_append_escaped(esc, 0u, sizeof(esc), "<img src=x onerror=\"1\">");
    for (wg_u32 i = 0u; esc[i] != '\0'; ++i) {
        if (esc[i] == '<' || esc[i] == '>') return 0;
    }

    if (wgal_fsys_validate_drive(0, 0, 0xFFFFu, 1) != '\0') return 0;
    if (wgal_fsys_validate_drive('C', 0, (1u << 2u), 1) != 'C') return 0;
    if (wgal_fsys_validate_drive('C', 0, (1u << 0u), 1) != '\0') return 0;

    wgal_auth_wipe(&st);
    return 1;
}

/* =========================================================================
 * Compact Freestanding ISO/IEC 18004 QR V1..V3 Byte-Mode EC-L Encoder
 * Packs row-major 1-bit dark modules directly into natv_card.qr_bits[144].
 * Returns dim (21, 25, or 29) on success, or 0 on error. (0 libc, 0 FP)
 * ========================================================================= */
static inline wg_u8 wgal_qr_gf_mul(wg_u8 a, wg_u8 b) {
    wg_u8 r = 0u;
    for (wg_u32 i = 0u; i < 8u; ++i) {
        if (b & 1u) r ^= a;
        wg_u8 hi = (wg_u8)(a & 0x80u);
        a = (wg_u8)(a << 1u);
        if (hi) a ^= 0x1Du;
        b >>= 1u;
    }
    return r;
}

static inline void wgal_qr_set_bit(wg_u8 bits[144], wg_u32 dim, wg_u32 x, wg_u32 y) {
    wg_u32 idx = y * dim + x;
    wg_u32 bi  = idx >> 3u;
    if (bi < 144u) bits[bi] = (wg_u8)(bits[bi] | (wg_u8)(1u << (idx & 7u)));
}

static inline int wgal_qr_is_func(wg_u32 ver, wg_u32 dim, wg_u32 r, wg_u32 c) {
    if ((r <= 8u && c <= 8u) || (r <= 8u && c >= dim - 8u) || (r >= dim - 8u && c <= 8u)) return 1;
    if (r == 6u || c == 6u) return 1;
    if (ver >= 2u) {
        wg_u32 ac = (ver == 2u) ? 18u : 22u;
        if (r + 2u >= ac && r <= ac + 2u && c + 2u >= ac && c <= ac + 2u) return 1;
    }
    return 0;
}

static inline wg_u32 wgal_encode_natv_qr(const char *text, wg_u32 len, wg_u8 bits_out[144]) {
    if (!bits_out) return 0u;
    wgal_zero(bits_out, 144u);
    if (!text || len == 0u || len > 53u) return 0u;

    wg_u32 ver, dim, data_cw, ec_len;
    if (len <= 17u)      { ver = 1u; dim = 21u; data_cw = 19u; ec_len =  7u; }
    else if (len <= 32u) { ver = 2u; dim = 25u; data_cw = 34u; ec_len = 10u; }
    else                 { ver = 3u; dim = 29u; data_cw = 55u; ec_len = 15u; }

    /* Byte-mode (0100) + 8b length + payload + 4b terminator (0000) + 0xEC/0x11 pad */
    wg_u8 cw[70];
    wgal_zero(cw, (wg_u32)sizeof(cw));
    cw[0] = (wg_u8)(0x40u | ((len >> 4u) & 0x0Fu));
    wg_u8 prev_lo = (wg_u8)(len & 0x0Fu);
    for (wg_u32 i = 0u; i < len; ++i) {
        wg_u8 b = (wg_u8)text[i];
        cw[i + 1u] = (wg_u8)((prev_lo << 4u) | (b >> 4u));
        prev_lo    = (wg_u8)(b & 0x0Fu);
    }
    cw[len + 1u] = (wg_u8)(prev_lo << 4u);
    wg_u32 pos = len + 2u, flip = 0u;
    while (pos < data_cw) {
        cw[pos++] = (flip == 0u) ? 0xECu : 0x11u;
        flip ^= 1u;
    }

    /* GF(256) Reed-Solomon ECC (poly 0x11D, single block for V1-L/V2-L/V3-L) */
    wg_u8 gen[16];
    wgal_zero(gen, (wg_u32)sizeof(gen));
    gen[0] = 1u;
    wg_u8 root = 1u;
    for (wg_u32 i = 0u; i < ec_len; ++i) {
        for (wg_u32 j = i + 1u; j > 0u; --j) {
            gen[j] = (wg_u8)(gen[j - 1u] ^ wgal_qr_gf_mul(gen[j], root));
        }
        gen[0] = wgal_qr_gf_mul(gen[0], root);
        root = wgal_qr_gf_mul(root, 2u);
    }
    wg_u8 *ecc = cw + data_cw;
    for (wg_u32 i = 0u; i < data_cw; ++i) {
        wg_u8 fac = (wg_u8)(cw[i] ^ ecc[0]);
        for (wg_u32 j = 0u; j + 1u < ec_len; ++j) {
            ecc[j] = (wg_u8)(ecc[j + 1u] ^ wgal_qr_gf_mul(gen[ec_len - 1u - j], fac));
        }
        ecc[ec_len - 1u] = wgal_qr_gf_mul(gen[0], fac);
    }

    /* 3 Finder patterns: (0,0), (0,dim-7), (dim-7,0) */
    wg_u32 fpos[3][2] = { { 0u, 0u }, { 0u, dim - 7u }, { dim - 7u, 0u } };
    for (wg_u32 k = 0u; k < 3u; ++k) {
        for (wg_u32 dr = 0u; dr < 7u; ++dr) {
            for (wg_u32 dc = 0u; dc < 7u; ++dc) {
                if (dr == 0u || dr == 6u || dc == 0u || dc == 6u ||
                    (dr >= 2u && dr <= 4u && dc >= 2u && dc <= 4u)) {
                    wgal_qr_set_bit(bits_out, dim, fpos[k][1] + dc, fpos[k][0] + dr);
                }
            }
        }
    }
    /* Timing patterns */
    for (wg_u32 i = 8u; i < dim - 8u; ++i) {
        if ((i & 1u) == 0u) {
            wgal_qr_set_bit(bits_out, dim, i, 6u);
            wgal_qr_set_bit(bits_out, dim, 6u, i);
        }
    }
    /* Alignment pattern for V2 (18,18) & V3 (22,22) */
    if (ver >= 2u) {
        wg_u32 ac = (ver == 2u) ? 18u : 22u;
        for (wg_i32 dr = -2; dr <= 2; ++dr) {
            for (wg_i32 dc = -2; dc <= 2; ++dc) {
                if (dr == -2 || dr == 2 || dc == -2 || dc == 2 || (dr == 0 && dc == 0)) {
                    wgal_qr_set_bit(bits_out, dim, (wg_u32)((wg_i32)ac + dc), (wg_u32)((wg_i32)ac + dr));
                }
            }
        }
    }
    /* Fixed dark module at (row=dim-8, col=8) */
    wgal_qr_set_bit(bits_out, dim, 8u, dim - 8u);

    /* BCH(15,5) format bits for EC-L (01) + Mask 0 (000) -> 0x77C4 */
    static const wg_u8 r1[15] = { 8u,8u,8u,8u,8u,8u,8u,8u, 7u,5u,4u,3u,2u,1u,0u };
    static const wg_u8 c1[15] = { 0u,1u,2u,3u,4u,5u,7u,8u, 8u,8u,8u,8u,8u,8u,8u };
    const wg_u32 fmt15 = 0x77C4u;
    for (wg_u32 i = 0u; i < 15u; ++i) {
        if ((fmt15 >> (14u - i)) & 1u) wgal_qr_set_bit(bits_out, dim, (wg_u32)c1[i], (wg_u32)r1[i]);
    }
    for (wg_u32 i = 0u; i < 7u; ++i) {
        if ((fmt15 >> (14u - i)) & 1u) wgal_qr_set_bit(bits_out, dim, 8u, dim - 1u - i);
    }
    for (wg_u32 i = 0u; i < 8u; ++i) {
        if ((fmt15 >> (7u - i)) & 1u) wgal_qr_set_bit(bits_out, dim, dim - 8u + i, 8u);
    }

    /* Data + ECC placement in ISO zig-zag order with Mask 0 ((r + c) % 2 == 0) */
    wg_u32 total_bits = (data_cw + ec_len) * 8u;
    wg_u32 bi = 0u;
    int upward = 1;
    for (wg_i32 col = (wg_i32)dim - 1; col >= 0; col -= 2) {
        if (col == 6) col--;
        for (wg_u32 step = 0u; step < dim; ++step) {
            wg_u32 r = upward ? (dim - 1u - step) : step;
            for (wg_u32 dc = 0u; dc < 2u; ++dc) {
                wg_u32 c = (wg_u32)col - dc;
                if (wgal_qr_is_func(ver, dim, r, c)) continue;
                wg_u8 bit = 0u;
                if (bi < total_bits) {
                    bit = (wg_u8)((cw[bi >> 3u] >> (7u - (bi & 7u))) & 1u);
                    bi++;
                }
                if (((r + c) & 1u) == 0u) bit ^= 1u;
                if (bit) wgal_qr_set_bit(bits_out, dim, c, r);
            }
        }
        upward ^= 1;
    }
    return dim;
}

#endif /* WAVE36_WIFI_GALLERY_CORE_H */
