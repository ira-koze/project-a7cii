/*
 * srt_stream_core.h — Wave 39 Deliverable 1: Pure Freestanding Integer Baseline JPEG Encoder,
 *                     MPEG-TS-over-SRT Packetizer, Constant-Time PIN/Passphrase Security Engine,
 *                     and Strict-CSP HTTP MJPEG Protocol Core (`srt_stream_c2_v1`)
 *
 * Target: Sony ILCE-7CM2 (a7C II, Firmware Ver. 2.01, ARMv8.0-A Cortex-A53)
 *
 * Properties:
 *   - 100% pure integer C11: 0 float/double, 0 NEON/SIMD, 0 libc, 0 malloc, 0 static mutable globals.
 *   - 0 pointer tables in .rodata (0 R_AARCH64_ABS64 / 0 Section 1B internal ASCII pointers).
 *   - Verified Ver. 2.01 libsrt.so.1.4 (Haivision SRT v1.4.4, 0x00010404) SRTO_* constants
 *     from CSrtConfig::set @ 0x00063b68 jump table @ 0x0006d610.
 *   - Constant-time 6-digit PIN + 12-char SRT passphrase, 5-strike 300 s lockout (HTTP 429),
 *     HttpOnly SameSite=Strict session cookie, strict CSP & nosniff, zero CDN, zero JS/DOM injection.
 */
#ifndef WAVE39_SRT_STREAM_CORE_H
#define WAVE39_SRT_STREAM_CORE_H

typedef unsigned char      sr_u8;
typedef unsigned short     sr_u16;
typedef short              sr_i16;
typedef unsigned int       sr_u32;
typedef int                sr_i32;
typedef unsigned long long sr_u64;
typedef long long          sr_i64;

/* ---- Module Identity & Menu Modes ---- */
#define SRTM_MAGIC              0x4D545253u /* 'SRTM' */
#define SRTM_VERSION            1u
#define SRTM_NROWS              6u
#define UX_SRC_SRTMON           51u

#define SRTM_MODE_OFF           0u
#define SRTM_MODE_PROBE         1u
#define SRTM_MODE_SRT_ONLY      2u
#define SRTM_MODE_WEB_ONLY      3u
#define SRTM_MODE_DUAL          4u
#define SRTM_MODE_LOOPBACK      5u

/* Ports & Frame Geometry */
#define SRTM_SRT_PORT           9000u
#define SRTM_HTTP_PORT          8089u
#define SRTM_FRAME_W            320u
#define SRTM_FRAME_H            180u
#define SRTM_UYVY_BYTES         (SRTM_FRAME_W * SRTM_FRAME_H * 2u) /* 115,200 B */
#define SRTM_JPEG_CAP           49152u
#define SRTM_TS_CAP             65536u
#define SRTM_HTTP_BUF_CAP       4096u

/* Security Parameters */
#define SRTM_PIN_LEN            6u
#define SRTM_PASS_LEN           12u  /* Ver. 2.01 libsrt SRTO_PASSPHRASE requires 10..79 B */
#define SRTM_SESS_HEX_LEN       32u
#define SRTM_MAX_AUTH_STRIKES   5u
#define SRTM_LOCKOUT_MS         300000ULL /* 300 s */

/* Error Codes */
#define SRTM_ERR_OK             0u
#define SRTM_ERR_NO_DLSYM       1u
#define SRTM_ERR_NO_LIBSRT      2u
#define SRTM_ERR_SRT_SYM        3u
#define SRTM_ERR_SRT_SOCK       4u
#define SRTM_ERR_SRT_OPT        5u
#define SRTM_ERR_SRT_BIND       6u
#define SRTM_ERR_SRT_LISTEN     7u
#define SRTM_ERR_HTTP_SOCK      8u
#define SRTM_ERR_HTTP_BIND      9u
#define SRTM_ERR_SCRATCH        10u
#define SRTM_ERR_PTHREAD        11u
#define SRTM_ERR_RNG            12u
#define SRTM_ERR_JPEG           13u
#define SRTM_ERR_LOOPBACK       14u
#define SRTM_ERR_NO_WIFI        15u

/* ---- Ver. 2.01 libsrt.so.1.4 (v1.4.4 = 0x00010404) Verified Constants ---- */
#define SRTM_LIBSRT_EXPECT_VER  0x00010404u
#define SRTM_SRT_INVALID_SOCK   (-1)
#define SRTM_SRT_ERROR          (-1)
#define SRTM_SRT_LIVE_PAYLOAD   1316u /* 7 x 188-byte MPEG-TS packets */
#define SRTM_SRT_LATENCY_MS     120

/* Disassembly-verified CSrtConfig::set @ 0x63b68 (jump table @ 0x6d610) enum values: */
#define SRTM_SRTO_MSS           0
#define SRTM_SRTO_SNDSYN        1
#define SRTM_SRTO_RCVSYN        2
#define SRTM_SRTO_SNDTIMEO      13
#define SRTM_SRTO_RCVTIMEO      14
#define SRTM_SRTO_REUSEADDR     15
#define SRTM_SRTO_SENDER        21
#define SRTM_SRTO_TSBPDMODE     22
#define SRTM_SRTO_LATENCY       23
#define SRTM_SRTO_PASSPHRASE    26 /* len == 0 or 10..79 */
#define SRTM_SRTO_PBKEYLEN      27 /* 0, 16, 24, 32 */
#define SRTM_SRTO_STREAMID      46 /* <= 512 B */
#define SRTM_SRTO_MESSAGEAPI    48 /* bool */
#define SRTM_SRTO_PAYLOADSIZE   49 /* 0..1456 */
#define SRTM_SRTO_TRANSTYPE     50 /* 0=SRTT_LIVE, 1=SRTT_FILE */
#define SRTM_SRTO_CONNTIMEO     52 /* ms >= 0 */

#define SRTM_SRTT_LIVE          0
#define SRTM_SRTS_CONNECTED     5

/* Ver. 2.01 LC PRC RO Descriptor (0x0169D840 + 0x28, 192 B, dir == 0 strictly RO!) */
#define SRTM_CP_PRC_LC_BASE     0x0169D840u
#define SRTM_CP_PRC_LC_OFF      0x28u
#define SRTM_CP_PRC_LC_LEN      0xC0u
#define SRTM_PRC_LEVEL_BYTES    16u
#define SRTM_PRC_LEVELS         5u

#define SRTM_BANK_INVALID       0u
#define SRTM_BANK_LINUX_DRAM    1u
#define SRTM_BANK_CP_DRAM_5G    2u
#define SRTM_BANK_CP_DRAM_8G    3u

/* MPEG-TS Constants */
#define SRTM_TS_PKT_LEN         188u
#define SRTM_TS_PID_PAT         0x0000u
#define SRTM_TS_PID_PMT         0x1000u
#define SRTM_TS_PID_VID         0x0100u
#define SRTM_TS_STREAM_PRIVATE  0x06u /* Private PES carrying JFIF/MJPEG AU */

/* HTTP Request Method / Route Codes */
#define SRTM_HTTP_METH_OTHER    0u
#define SRTM_HTTP_METH_GET      1u
#define SRTM_HTTP_METH_POST     2u
#define SRTM_HTTP_METH_HEAD     3u

#define SRTM_ROUTE_NOT_FOUND    0u
#define SRTM_ROUTE_INDEX        1u /* GET / */
#define SRTM_ROUTE_STREAM       2u /* GET /stream */
#define SRTM_ROUTE_AUTH         3u /* POST /api/auth */
#define SRTM_ROUTE_STATUS       4u /* GET /api/status */

/* Lock-free HUD Telemetry Snapshot (64 B @ H.data + 0x0200) */
#define SRTM_HUD_DATA_OFF       0x0200u
struct srtm_hud_telemetry {
    sr_u32 magic;          /* +0x00: SRTM_MAGIC ('SRTM') */
    sr_u32 version;        /* +0x04: 1u */
    sr_u32 mode;           /* +0x08: SRTM_MODE_* */
    sr_u32 srt_active;     /* +0x0c: 1 if UDP :9000 listener live */
    sr_u32 http_active;    /* +0x10: 1 if TCP :8089 server live */
    sr_u32 srt_clients;    /* +0x14: 0 or 1 active SRT viewer */
    sr_u32 http_clients;   /* +0x18: 0 or 1 active HTTP MJPEG viewer */
    sr_u32 frames_sent;    /* +0x1c: total encoded JPEG frames streamed */
    sr_u32 last_jpeg_len;  /* +0x20: last JPEG payload size (bytes) */
    sr_u32 ip_be32;        /* +0x24: IPv4 address (network byte order, 0 if none) */
    char   pin[8];         /* +0x28: 6-digit NUL-terminated active PIN */
    char   pass[16];       /* +0x30: 12-char NUL-terminated active SRT passphrase */
};
_Static_assert(sizeof(struct srtm_hud_telemetry) == 0x40u, "srtm_hud_telemetry must be 64 B");

struct srtm_prc_desc {
    sr_u64 y_phys;
    sr_u32 cp_addr;
    sr_u32 row_stride;
    sr_u32 bank;
    sr_u16 valid_w;
    sr_u16 valid_h;
    sr_u16 canvas_w;
    sr_u16 height;
    sr_u32 level;
};

struct srtm_auth_state {
    char   pin[8];                             /* 6 digits + NUL */
    char   passphrase[16];                     /* 12 alnum + NUL */
    char   sess_token[SRTM_SESS_HEX_LEN + 1u]; /* 32 hex + NUL */
    sr_u32 strikes;
    sr_u64 lockout_until_ms;
    sr_u32 active;
};

struct srtm_http_req {
    sr_u32 method;
    sr_u32 route;
    sr_u32 has_pin;
    sr_u32 has_cookie;
    char   pin_val[16];
    char   cookie_val[40];
    sr_u32 body_off;
    sr_u32 body_len;
};

/* =========================================================================
 * 1. Small Pure-Integer Utilities & Constant-Time Security Primitives
 * ========================================================================= */

static inline sr_u16 srtm_rd_u16(const sr_u8 *p) {
    return (sr_u16)((sr_u16)p[0] | ((sr_u16)p[1] << 8u));
}

static inline sr_u32 srtm_rd_u32(const sr_u8 *p) {
    return (sr_u32)p[0] | ((sr_u32)p[1] << 8u) | ((sr_u32)p[2] << 16u) | ((sr_u32)p[3] << 24u);
}

static inline sr_u64 srtm_rd_u64(const sr_u8 *p) {
    return (sr_u64)srtm_rd_u32(p) | ((sr_u64)srtm_rd_u32(p + 4u) << 32u);
}

static inline sr_u32 srtm_strlen(const char *s) {
    sr_u32 n = 0u;
    if (!s) return 0u;
    while (s[n] != '\0') n++;
    return n;
}

/* Constant-time fixed-length byte equality (returns 1 if identical, 0 otherwise). */
static inline int srtm_ct_eq(const char *a, const char *b, sr_u32 len) {
    sr_u8 diff = 0u;
    if (!a || !b || len == 0u) return 0;
    for (sr_u32 i = 0u; i < len; i++) {
        diff |= (sr_u8)((sr_u8)a[i] ^ (sr_u8)b[i]);
    }
    return (diff == 0u) ? 1 : 0;
}

/* Derive random 6-digit PIN, 12-char alphanumeric SRT passphrase, and 32-hex session token
 * from 40 bytes of CSPRNG entropy. Rejects all-zero entropy. */
static inline int srtm_auth_init_from_entropy(struct srtm_auth_state *st, const sr_u8 ent[40]) {
    static const char k_pass_alpha[] = "ABCDEFGHJKLMNPQRSTUVWXYZ23456789"; /* 32 unambiguous chars */
    static const char k_hex[]        = "0123456789abcdef";
    if (!st || !ent) return 0;
    sr_u8 acc = 0u;
    for (sr_u32 i = 0u; i < 40u; i++) acc |= ent[i];
    if (acc == 0u) return 0;

    for (sr_u32 i = 0u; i < SRTM_PIN_LEN; i++) {
        sr_u32 v = ((sr_u32)ent[i] | ((sr_u32)ent[i + 6u] << 8u)) % 10u;
        st->pin[i] = (char)('0' + v);
    }
    st->pin[SRTM_PIN_LEN] = '\0';

    for (sr_u32 i = 0u; i < SRTM_PASS_LEN; i++) {
        st->passphrase[i] = k_pass_alpha[ent[12u + i] & 31u];
    }
    st->passphrase[SRTM_PASS_LEN] = '\0';

    for (sr_u32 i = 0u; i < 16u; i++) {
        sr_u8 b = ent[24u + i];
        st->sess_token[i * 2u]      = k_hex[(b >> 4u) & 0xFu];
        st->sess_token[i * 2u + 1u] = k_hex[b & 0xFu];
    }
    st->sess_token[SRTM_SESS_HEX_LEN] = '\0';
    st->strikes          = 0u;
    st->lockout_until_ms = 0ULL;
    st->active           = 1u;
    return 1;
}

static inline int srtm_auth_is_locked(const struct srtm_auth_state *st, sr_u64 now_ms) {
    if (!st || !st->active) return 1;
    return (st->lockout_until_ms != 0ULL && now_ms < st->lockout_until_ms) ? 1 : 0;
}

/* Constant-time PIN check with 5-strike 300 s lockout.
 * Returns: 1 = OK, 0 = bad PIN (401), -1 = locked out (429). */
static inline int srtm_auth_verify_pin(struct srtm_auth_state *st, const char *cand, sr_u64 now_ms) {
    if (!st || !st->active) return 0;
    if (st->lockout_until_ms != 0ULL) {
        if (now_ms < st->lockout_until_ms) return -1;
        st->lockout_until_ms = 0ULL;
        st->strikes = 0u;
    }
    char norm[SRTM_PIN_LEN];
    sr_u32 clen = 0u;
    if (cand) {
        while (cand[clen] != '\0' && clen < 32u) clen++;
    }
    for (sr_u32 i = 0u; i < SRTM_PIN_LEN; i++) {
        norm[i] = (cand && i < clen) ? cand[i] : '\0';
    }
    int eq = srtm_ct_eq(norm, st->pin, SRTM_PIN_LEN);
    int len_ok = (clen == SRTM_PIN_LEN) ? 1 : 0;
    if (eq & len_ok) {
        st->strikes = 0u;
        return 1;
    }
    st->strikes++;
    if (st->strikes >= SRTM_MAX_AUTH_STRIKES) {
        st->lockout_until_ms = now_ms + SRTM_LOCKOUT_MS;
        return -1;
    }
    return 0;
}

static inline int srtm_auth_verify_cookie(const struct srtm_auth_state *st, const char *tok) {
    if (!st || !st->active || !tok) return 0;
    sr_u32 len = srtm_strlen(tok);
    if (len != SRTM_SESS_HEX_LEN) return 0;
    return srtm_ct_eq(tok, st->sess_token, SRTM_SESS_HEX_LEN);
}

static inline sr_u32 srtm_fmt_u32_dec(char *dst, sr_u32 cap, sr_u32 val) {
    char tmp[12];
    sr_u32 n = 0u;
    if (!dst || cap == 0u) return 0u;
    do {
        tmp[n++] = (char)('0' + (val % 10u));
        val /= 10u;
    } while (val != 0u && n < 11u);
    sr_u32 out = 0u;
    while (n > 0u && out + 1u < cap) {
        dst[out++] = tmp[--n];
    }
    dst[out] = '\0';
    return out;
}

static inline sr_u32 srtm_fmt_ipv4(char *dst, sr_u32 cap, sr_u32 ip_be32) {
    if (!dst || cap < 8u) return 0u;
    sr_u32 b0 = ip_be32 & 0xFFu;
    sr_u32 b1 = (ip_be32 >> 8u) & 0xFFu;
    sr_u32 b2 = (ip_be32 >> 16u) & 0xFFu;
    sr_u32 b3 = (ip_be32 >> 24u) & 0xFFu;
    sr_u32 p = 0u;
    p += srtm_fmt_u32_dec(dst + p, cap - p, b0);
    if (p + 1u < cap) dst[p++] = '.';
    p += srtm_fmt_u32_dec(dst + p, cap - p, b1);
    if (p + 1u < cap) dst[p++] = '.';
    p += srtm_fmt_u32_dec(dst + p, cap - p, b2);
    if (p + 1u < cap) dst[p++] = '.';
    p += srtm_fmt_u32_dec(dst + p, cap - p, b3);
    dst[p] = '\0';
    return p;
}

static inline sr_u32 srtm_append_cstr(char *dst, sr_u32 cap, sr_u32 pos, const char *src) {
    if (!dst || !src || pos >= cap) return pos;
    while (*src != '\0' && pos + 1u < cap) {
        dst[pos++] = *src++;
    }
    dst[pos] = '\0';
    return pos;
}

/* Format concise ASCII OSD toast strings (fits UX_TOAST_MAX_MSG = 48 B) */
static inline void srtm_fmt_probe_toast(char *out, sr_u32 cap, sr_u32 ip_be32, int srt_ok) {
    char ip[20];
    sr_u32 p = 0u;
    if (!out || cap == 0u) return;
    out[0] = '\0';
    if (!srt_ok) {
        (void)srtm_append_cstr(out, cap, 0u, "SRT LIB MISSING");
        return;
    }
    if (ip_be32 == 0u) {
        (void)srtm_append_cstr(out, cap, 0u, "SRT READY \xc2\xb7 NO WLAN0 IP");
        return;
    }
    srtm_fmt_ipv4(ip, (sr_u32)sizeof(ip), ip_be32);
    p = srtm_append_cstr(out, cap, p, "SRT READY \xc2\xb7 ");
    p = srtm_append_cstr(out, cap, p, ip);
    (void)srtm_append_cstr(out, cap, p, ":9000");
}

static inline void srtm_fmt_web_toast(char *out, sr_u32 cap, sr_u32 ip_be32, const char *pin) {
    char ip[20];
    sr_u32 p = 0u;
    if (!out || cap == 0u) return;
    out[0] = '\0';
    if (ip_be32 != 0u) {
        srtm_fmt_ipv4(ip, (sr_u32)sizeof(ip), ip_be32);
    } else {
        (void)srtm_append_cstr(ip, (sr_u32)sizeof(ip), 0u, "127.0.0.1");
    }
    p = srtm_append_cstr(out, cap, p, ip);
    p = srtm_append_cstr(out, cap, p, ":8089 \xc2\xb7 PIN ");
    (void)srtm_append_cstr(out, cap, p, pin ? pin : "000000");
}

static inline void srtm_fmt_srt_toast(char *out, sr_u32 cap, sr_u32 ip_be32, const char *pass) {
    char ip[20];
    sr_u32 p = 0u;
    if (!out || cap == 0u) return;
    out[0] = '\0';
    if (ip_be32 != 0u) {
        srtm_fmt_ipv4(ip, (sr_u32)sizeof(ip), ip_be32);
    } else {
        (void)srtm_append_cstr(ip, (sr_u32)sizeof(ip), 0u, "127.0.0.1");
    }
    p = srtm_append_cstr(out, cap, p, "SRT ");
    p = srtm_append_cstr(out, cap, p, ip);
    p = srtm_append_cstr(out, cap, p, ":9000 ");
    (void)srtm_append_cstr(out, cap, p, pass ? pass : "");
}

/* =========================================================================
 * 2. Ver. 2.01 LC PRC Descriptor Parser (100% RO DMA Target Validation)
 * ========================================================================= */

static inline sr_u32 srtm_classify_phys(sr_u64 phys, sr_u64 min_bytes, sr_u32 *out_cp_addr) {
    if (out_cp_addr) *out_cp_addr = 0u;
    if (phys == 0ULL || (phys & 0x3FULL) != 0ULL || min_bytes == 0ULL) return SRTM_BANK_INVALID;
    sr_u64 end = phys + min_bytes;
    if (end < phys) return SRTM_BANK_INVALID;
    if (phys >= 0x400000000ULL && end <= 0x500000000ULL) return SRTM_BANK_LINUX_DRAM;
    if (phys >= 0x500000000ULL && end <= 0x57E000000ULL) {
        if (out_cp_addr) *out_cp_addr = (sr_u32)(0x80000000ULL + (phys - 0x500000000ULL));
        return SRTM_BANK_CP_DRAM_5G;
    }
    if (phys >= 0x800000000ULL && end <= 0x880000000ULL) {
        if (out_cp_addr) *out_cp_addr = (sr_u32)(phys - 0x800000000ULL);
        return SRTM_BANK_CP_DRAM_8G;
    }
    return SRTM_BANK_INVALID;
}

static inline int srtm_parse_lc_prc_l1_first(const sr_u8 raw_192b[SRTM_CP_PRC_LC_LEN],
                                             struct srtm_prc_desc *out) {
    if (!raw_192b || !out) return 0;
    const sr_u8 *slot = raw_192b + SRTM_CP_PRC_LC_OFF;
    /* Prefer Level 1 (320x180, 640 B/row -> fast 30-DMA capture), fallback Level 0 (640x360) */
    const sr_u32 order[2] = { 1u, 0u };
    for (sr_u32 k = 0u; k < 2u; k++) {
        sr_u32 lvl = order[k];
        const sr_u8 *p = slot + lvl * SRTM_PRC_LEVEL_BYTES;
        sr_u64 phys     = srtm_rd_u64(p + 0u);
        sr_u16 canvas_w = srtm_rd_u16(p + 8u);
        sr_u16 height   = srtm_rd_u16(p + 10u);
        sr_u16 valid_w  = srtm_rd_u16(p + 12u);
        sr_u16 valid_h  = srtm_rd_u16(p + 14u);
        if (valid_w < 160u || valid_w > canvas_w || canvas_w > 1280u) continue;
        if ((valid_w & 1u) != 0u || (canvas_w & 1u) != 0u) continue;
        if (valid_h < 90u || valid_h > height || height > 720u) continue;
        sr_u32 stride = (sr_u32)canvas_w * 2u;
        sr_u32 cp_a = 0u;
        sr_u32 bank = srtm_classify_phys(phys, (sr_u64)stride * (sr_u64)valid_h, &cp_a);
        if (bank == SRTM_BANK_INVALID) continue;
        out->y_phys     = phys;
        out->cp_addr    = cp_a;
        out->row_stride = stride;
        out->bank       = bank;
        out->valid_w    = valid_w;
        out->valid_h    = valid_h;
        out->canvas_w   = canvas_w;
        out->height     = height;
        out->level      = lvl;
        return 1;
    }
    return 0;
}

/* Generate deterministic SMPTE-style color bars in 320x180 UYVY (for Self-Test Loopback & idle fallback) */
static inline void srtm_gen_test_bars_uyvy(sr_u8 *uyvy, sr_u32 frame_idx) {
    static const sr_u8 k_bars[8][3] = {
        { 235u, 128u, 128u }, { 210u,  16u, 146u }, { 170u, 166u,  16u }, { 145u,  54u,  34u },
        { 106u, 202u, 222u }, {  81u,  90u, 240u }, {  41u, 240u, 110u }, {  16u, 128u, 128u },
    };
    sr_u32 sweep_x = (frame_idx * 8u) % SRTM_FRAME_W;
    for (sr_u32 y = 0u; y < SRTM_FRAME_H; y++) {
        sr_u8 *row = uyvy + y * SRTM_FRAME_W * 2u;
        for (sr_u32 x = 0u; x < SRTM_FRAME_W; x += 2u) {
            sr_u32 b = (x * 8u) / SRTM_FRAME_W;
            if (b > 7u) b = 7u;
            sr_u8 luma = k_bars[b][0];
            sr_u8 cb   = k_bars[b][1];
            sr_u8 cr   = k_bars[b][2];
            if (y >= (SRTM_FRAME_H - 16u)) {
                sr_u32 d = (x >= sweep_x) ? (x - sweep_x) : (sweep_x - x);
                luma = (d < 12u) ? 235u : 28u;
                cb   = 128u;
                cr   = 128u;
            }
            row[x * 2u + 0u] = cb;
            row[x * 2u + 1u] = luma;
            row[x * 2u + 2u] = cr;
            row[x * 2u + 3u] = luma;
        }
    }
}

/* =========================================================================
 * 3. Zero-Allocation Pure-Integer Baseline JPEG Encoder (320x180 UYVY 4:2:2)
 *    Exact Integer Loeffler 8x8 FDCT + Annex K Quantization & Huffman Coding
 * ========================================================================= */

static const sr_u8 SRTM_ZIGZAG[64] = {
     0u,  1u,  8u, 16u,  9u,  2u,  3u, 10u,
    17u, 24u, 32u, 25u, 18u, 11u,  4u,  5u,
    12u, 19u, 26u, 33u, 40u, 48u, 41u, 34u,
    27u, 20u, 13u,  6u,  7u, 14u, 21u, 28u,
    35u, 42u, 49u, 56u, 57u, 50u, 43u, 36u,
    29u, 22u, 15u, 23u, 30u, 37u, 44u, 51u,
    58u, 59u, 52u, 45u, 38u, 31u, 39u, 46u,
    53u, 60u, 61u, 54u, 47u, 55u, 62u, 63u
};

static const sr_u8 SRTM_QT_Y[64] = {
     9u,  6u,  6u,  9u, 13u, 22u, 29u, 34u,
     7u,  7u,  8u, 11u, 15u, 32u, 34u, 31u,
     8u,  7u,  9u, 13u, 22u, 32u, 39u, 31u,
     8u, 10u, 12u, 16u, 29u, 49u, 45u, 35u,
    10u, 12u, 21u, 31u, 38u, 61u, 58u, 43u,
    13u, 20u, 31u, 36u, 45u, 58u, 63u, 52u,
    27u, 36u, 44u, 49u, 58u, 68u, 67u, 57u,
    40u, 52u, 53u, 55u, 63u, 56u, 58u, 55u
};

static const sr_u8 SRTM_QT_C[64] = {
    10u, 10u, 13u, 26u, 55u, 55u, 55u, 55u,
    10u, 12u, 15u, 37u, 55u, 55u, 55u, 55u,
    13u, 15u, 31u, 55u, 55u, 55u, 55u, 55u,
    26u, 37u, 55u, 55u, 55u, 55u, 55u, 55u,
    55u, 55u, 55u, 55u, 55u, 55u, 55u, 55u,
    55u, 55u, 55u, 55u, 55u, 55u, 55u, 55u,
    55u, 55u, 55u, 55u, 55u, 55u, 55u, 55u,
    55u, 55u, 55u, 55u, 55u, 55u, 55u, 55u
};

static const sr_u8 SRTM_DC_Y_BITS[16] = { 0u,1u,5u,1u,1u,1u,1u,1u,1u,0u,0u,0u,0u,0u,0u,0u };
static const sr_u8 SRTM_DC_Y_VALS[12] = { 0u,1u,2u,3u,4u,5u,6u,7u,8u,9u,10u,11u };

static const sr_u8 SRTM_DC_C_BITS[16] = { 0u,3u,1u,1u,1u,1u,1u,1u,1u,1u,1u,0u,0u,0u,0u,0u };
static const sr_u8 SRTM_DC_C_VALS[12] = { 0u,1u,2u,3u,4u,5u,6u,7u,8u,9u,10u,11u };

static const sr_u8 SRTM_AC_Y_BITS[16] = { 0u,2u,1u,3u,3u,2u,4u,3u,5u,5u,4u,4u,0u,0u,1u,0x7du };
static const sr_u8 SRTM_AC_Y_VALS[162] = {
    0x01u,0x02u,0x03u,0x00u,0x04u,0x11u,0x05u,0x12u,0x21u,0x31u,0x41u,0x06u,0x13u,0x51u,0x61u,0x07u,
    0x22u,0x71u,0x14u,0x32u,0x81u,0x91u,0xa1u,0x08u,0x23u,0x42u,0xb1u,0xc1u,0x15u,0x52u,0xd1u,0xf0u,
    0x24u,0x33u,0x62u,0x72u,0x82u,0x09u,0x0au,0x16u,0x17u,0x18u,0x19u,0x1au,0x25u,0x26u,0x27u,0x28u,
    0x29u,0x2au,0x34u,0x35u,0x36u,0x37u,0x38u,0x39u,0x3au,0x43u,0x44u,0x45u,0x46u,0x47u,0x48u,0x49u,
    0x4au,0x53u,0x54u,0x55u,0x56u,0x57u,0x58u,0x59u,0x5au,0x63u,0x64u,0x65u,0x66u,0x67u,0x68u,0x69u,
    0x6au,0x73u,0x74u,0x75u,0x76u,0x77u,0x78u,0x79u,0x7au,0x83u,0x84u,0x85u,0x86u,0x87u,0x88u,0x89u,
    0x8au,0x92u,0x93u,0x94u,0x95u,0x96u,0x97u,0x98u,0x99u,0x9au,0xa2u,0xa3u,0xa4u,0xa5u,0xa6u,0xa7u,
    0xa8u,0xa9u,0xaau,0xb2u,0xb3u,0xb4u,0xb5u,0xb6u,0xb7u,0xb8u,0xb9u,0xbau,0xc2u,0xc3u,0xc4u,0xc5u,
    0xc6u,0xc7u,0xc8u,0xc9u,0xcau,0xd2u,0xd3u,0xd4u,0xd5u,0xd6u,0xd7u,0xd8u,0xd9u,0xdau,0xe1u,0xe2u,
    0xe3u,0xe4u,0xe5u,0xe6u,0xe7u,0xe8u,0xe9u,0xeau,0xf1u,0xf2u,0xf3u,0xf4u,0xf5u,0xf6u,0xf7u,0xf8u,
    0xf9u,0xfau
};

static const sr_u8 SRTM_AC_C_BITS[16] = { 0u,2u,1u,2u,4u,4u,3u,4u,7u,5u,4u,4u,0u,1u,2u,0x77u };
static const sr_u8 SRTM_AC_C_VALS[162] = {
    0x00u,0x01u,0x02u,0x03u,0x11u,0x04u,0x05u,0x21u,0x31u,0x06u,0x12u,0x41u,0x51u,0x07u,0x61u,0x71u,
    0x13u,0x22u,0x32u,0x81u,0x08u,0x14u,0x42u,0x91u,0xa1u,0xb1u,0xc1u,0x09u,0x23u,0x33u,0x52u,0xf0u,
    0x15u,0x62u,0x72u,0xd1u,0x0au,0x16u,0x24u,0x34u,0xe1u,0x25u,0xf1u,0x17u,0x18u,0x19u,0x1au,0x26u,
    0x27u,0x28u,0x29u,0x2au,0x35u,0x36u,0x37u,0x38u,0x39u,0x3au,0x43u,0x44u,0x45u,0x46u,0x47u,0x48u,
    0x49u,0x4au,0x53u,0x54u,0x55u,0x56u,0x57u,0x58u,0x59u,0x5au,0x63u,0x64u,0x65u,0x66u,0x67u,0x68u,
    0x69u,0x6au,0x73u,0x74u,0x75u,0x76u,0x77u,0x78u,0x79u,0x7au,0x82u,0x83u,0x84u,0x85u,0x86u,0x87u,
    0x88u,0x89u,0x8au,0x92u,0x93u,0x94u,0x95u,0x96u,0x97u,0x98u,0x99u,0x9au,0xa2u,0xa3u,0xa4u,0xa5u,
    0xa6u,0xa7u,0xa8u,0xa9u,0xaau,0xb2u,0xb3u,0xb4u,0xb5u,0xb6u,0xb7u,0xb8u,0xb9u,0xbau,0xc2u,0xc3u,
    0xc4u,0xc5u,0xc6u,0xc7u,0xc8u,0xc9u,0xcau,0xd2u,0xd3u,0xd4u,0xd5u,0xd6u,0xd7u,0xd8u,0xd9u,0xdau,
    0xe2u,0xe3u,0xe4u,0xe5u,0xe6u,0xe7u,0xe8u,0xe9u,0xeau,0xf2u,0xf3u,0xf4u,0xf5u,0xf6u,0xf7u,0xf8u,
    0xf9u,0xfau
};

struct srtm_huff_tbl {
    sr_u16 code[256];
    sr_u8  len[256];
};

struct srtm_jpeg_ctx {
    struct srtm_huff_tbl dc_y, ac_y, dc_c, ac_c;
    sr_u8  *out;
    sr_u32  cap;
    sr_u32  pos;
    sr_u32  bitbuf;
    sr_u32  bitcnt;
    sr_u32  overflow;
};

static inline void srtm_build_huff(struct srtm_huff_tbl *t, const sr_u8 bits[16], const sr_u8 *vals) {
    for (sr_u32 i = 0u; i < 256u; i++) { t->code[i] = 0u; t->len[i] = 0u; }
    sr_u32 code = 0u, k = 0u;
    for (sr_u32 b = 1u; b <= 16u; b++) {
        sr_u32 cnt = bits[b - 1u];
        for (sr_u32 j = 0u; j < cnt; j++) {
            sr_u8 sym = vals[k++];
            t->code[sym] = (sr_u16)code;
            t->len[sym]  = (sr_u8)b;
            code++;
        }
        code <<= 1u;
    }
}

static inline void srtm_jp_byte(struct srtm_jpeg_ctx *c, sr_u8 b) {
    if (c->pos < c->cap) c->out[c->pos++] = b;
    else c->overflow = 1u;
}

static inline void srtm_jp_be16(struct srtm_jpeg_ctx *c, sr_u16 v) {
    srtm_jp_byte(c, (sr_u8)(v >> 8u));
    srtm_jp_byte(c, (sr_u8)(v & 0xFFu));
}

static inline void srtm_jp_put_bits(struct srtm_jpeg_ctx *c, sr_u32 val, sr_u32 nbits) {
    c->bitbuf = (c->bitbuf << nbits) | (val & ((1u << nbits) - 1u));
    c->bitcnt += nbits;
    while (c->bitcnt >= 8u) {
        c->bitcnt -= 8u;
        sr_u8 b = (sr_u8)((c->bitbuf >> c->bitcnt) & 0xFFu);
        srtm_jp_byte(c, b);
        if (b == 0xFFu) srtm_jp_byte(c, 0x00u);
    }
}

static inline void srtm_jp_flush_bits(struct srtm_jpeg_ctx *c) {
    if (c->bitcnt > 0u) {
        srtm_jp_put_bits(c, (1u << (8u - c->bitcnt)) - 1u, 8u - c->bitcnt);
    }
}

static inline sr_u32 srtm_jp_cat(sr_i32 v) {
    sr_u32 a = (v < 0) ? (sr_u32)(-v) : (sr_u32)v;
    sr_u32 n = 0u;
    while (a != 0u) { a >>= 1u; n++; }
    return n;
}

/* Exact IJG/Loeffler 8x8 Integer FDCT (13-bit fractional constants).
 * Input: 64 level-shifted samples in [-128..127].
 * Output: 64 DCT coefficients scaled by 8x (ready for integer division by 8 * Q[i]). */
static inline void srtm_fdct_8x8_int(sr_i32 data[64]) {
    for (sr_u32 r = 0u; r < 8u; r++) {
        sr_i32 *p = data + r * 8u;
        sr_i32 tmp0  = p[0] + p[7];
        sr_i32 tmp7  = p[0] - p[7];
        sr_i32 tmp1  = p[1] + p[6];
        sr_i32 tmp6  = p[1] - p[6];
        sr_i32 tmp2  = p[2] + p[5];
        sr_i32 tmp5  = p[2] - p[5];
        sr_i32 tmp3  = p[3] + p[4];
        sr_i32 tmp4  = p[3] - p[4];

        sr_i32 tmp10 = tmp0 + tmp3;
        sr_i32 tmp13 = tmp0 - tmp3;
        sr_i32 tmp11 = tmp1 + tmp2;
        sr_i32 tmp12 = tmp1 - tmp2;

        p[0] = (tmp10 + tmp11) << 2;
        p[4] = (tmp10 - tmp11) << 2;

        sr_i32 z1 = (tmp12 + tmp13) * 4433;
        p[2] = (z1 + tmp13 * 6270 + (1 << 10)) >> 11;
        p[6] = (z1 - tmp12 * 15137 + (1 << 10)) >> 11;

        sr_i32 z2 = tmp4 + tmp7;
        sr_i32 z3 = tmp5 + tmp6;
        sr_i32 z4 = tmp4 + tmp6;
        sr_i32 z5 = tmp5 + tmp7;
        sr_i32 z6 = (z4 + z5) * 9633;

        tmp4 *= 2446;
        tmp5 *= 16819;
        tmp6 *= 25172;
        tmp7 *= 12299;
        z2   *= -7373;
        z3   *= -20995;
        z4   *= -16069;
        z5   *= -3196;

        z4 += z6;
        z5 += z6;
        p[7] = (tmp4 + z2 + z4 + (1 << 10)) >> 11;
        p[5] = (tmp5 + z3 + z5 + (1 << 10)) >> 11;
        p[3] = (tmp6 + z3 + z4 + (1 << 10)) >> 11;
        p[1] = (tmp7 + z2 + z5 + (1 << 10)) >> 11;
    }

    for (sr_u32 c = 0u; c < 8u; c++) {
        sr_i32 *p = data + c;
        sr_i32 tmp0  = p[0]  + p[56];
        sr_i32 tmp7  = p[0]  - p[56];
        sr_i32 tmp1  = p[8]  + p[48];
        sr_i32 tmp6  = p[8]  - p[48];
        sr_i32 tmp2  = p[16] + p[40];
        sr_i32 tmp5  = p[16] - p[40];
        sr_i32 tmp3  = p[24] + p[32];
        sr_i32 tmp4  = p[24] - p[32];

        sr_i32 tmp10 = tmp0 + tmp3;
        sr_i32 tmp13 = tmp0 - tmp3;
        sr_i32 tmp11 = tmp1 + tmp2;
        sr_i32 tmp12 = tmp1 - tmp2;

        p[0]  = (tmp10 + tmp11 + 2) >> 2;
        p[32] = (tmp10 - tmp11 + 2) >> 2;

        sr_i32 z1 = (tmp12 + tmp13) * 4433;
        p[16] = (z1 + tmp13 * 6270 + (1 << 14)) >> 15;
        p[48] = (z1 - tmp12 * 15137 + (1 << 14)) >> 15;

        sr_i32 z2 = tmp4 + tmp7;
        sr_i32 z3 = tmp5 + tmp6;
        sr_i32 z4 = tmp4 + tmp6;
        sr_i32 z5 = tmp5 + tmp7;
        sr_i32 z6 = (z4 + z5) * 9633;

        tmp4 *= 2446;
        tmp5 *= 16819;
        tmp6 *= 25172;
        tmp7 *= 12299;
        z2   *= -7373;
        z3   *= -20995;
        z4   *= -16069;
        z5   *= -3196;

        z4 += z6;
        z5 += z6;
        p[56] = (tmp4 + z2 + z4 + (1 << 14)) >> 15;
        p[40] = (tmp5 + z3 + z5 + (1 << 14)) >> 15;
        p[24] = (tmp6 + z3 + z4 + (1 << 14)) >> 15;
        p[8]  = (tmp7 + z2 + z5 + (1 << 14)) >> 15;
    }
}

static inline void srtm_jp_encode_block(struct srtm_jpeg_ctx *c,
                                        sr_i32 blk[64],
                                        const sr_u8 qt[64],
                                        const struct srtm_huff_tbl *dc_t,
                                        const struct srtm_huff_tbl *ac_t,
                                        sr_i32 *prev_dc) {
    srtm_fdct_8x8_int(blk);

    sr_i32 qblk[64];
    for (sr_u32 i = 0u; i < 64u; i++) {
        sr_i32 v = blk[SRTM_ZIGZAG[i]];
        sr_i32 q = (sr_i32)qt[SRTM_ZIGZAG[i]] * 8;
        if (v >= 0) qblk[i] = (v + (q >> 1)) / q;
        else        qblk[i] = -(((-v) + (q >> 1)) / q);
    }

    sr_i32 diff = qblk[0] - *prev_dc;
    *prev_dc = qblk[0];
    sr_u32 cat = srtm_jp_cat(diff);
    if (cat > 11u) cat = 11u;
    srtm_jp_put_bits(c, dc_t->code[cat], dc_t->len[cat]);
    if (cat != 0u) {
        sr_u32 bits = (diff < 0) ? (sr_u32)(diff + ((1 << cat) - 1)) : (sr_u32)diff;
        srtm_jp_put_bits(c, bits, cat);
    }

    sr_u32 last_nz = 63u;
    while (last_nz > 0u && qblk[last_nz] == 0) last_nz--;
    if (last_nz == 0u) {
        srtm_jp_put_bits(c, ac_t->code[0x00u], ac_t->len[0x00u]);
        return;
    }
    sr_u32 run = 0u;
    for (sr_u32 i = 1u; i <= last_nz; i++) {
        sr_i32 v = qblk[i];
        if (v == 0) {
            run++;
            continue;
        }
        while (run >= 16u) {
            srtm_jp_put_bits(c, ac_t->code[0xF0u], ac_t->len[0xF0u]);
            run -= 16u;
        }
        sr_u32 ac_cat = srtm_jp_cat(v);
        if (ac_cat > 10u) ac_cat = 10u;
        sr_u8 sym = (sr_u8)((run << 4u) | ac_cat);
        srtm_jp_put_bits(c, ac_t->code[sym], ac_t->len[sym]);
        sr_u32 bits = (v < 0) ? (sr_u32)(v + ((1 << ac_cat) - 1)) : (sr_u32)v;
        srtm_jp_put_bits(c, bits, ac_cat);
        run = 0u;
    }
    if (last_nz < 63u) {
        srtm_jp_put_bits(c, ac_t->code[0x00u], ac_t->len[0x00u]);
    }
}

static inline void srtm_jp_emit_dht(struct srtm_jpeg_ctx *c, sr_u8 tc_th,
                                    const sr_u8 bits[16], const sr_u8 *vals, sr_u32 nvals) {
    srtm_jp_be16(c, 0xFFC4u);
    srtm_jp_be16(c, (sr_u16)(2u + 1u + 16u + nvals));
    srtm_jp_byte(c, tc_th);
    for (sr_u32 i = 0u; i < 16u; i++) srtm_jp_byte(c, bits[i]);
    for (sr_u32 i = 0u; i < nvals; i++) srtm_jp_byte(c, vals[i]);
}

/* Encode WxH packed UYVY into a complete baseline 4:2:2 JFIF JPEG image.
 * Returns JPEG byte length on success (> 0), or 0 on error/overflow. */
static inline sr_u32 srtm_encode_uyvy_jpeg(const sr_u8 *uyvy, sr_u32 w, sr_u32 h,
                                           sr_u8 *out_buf, sr_u32 out_cap) {
    if (!uyvy || !out_buf || out_cap < 1024u || w == 0u || h == 0u || (w & 1u) != 0u) return 0u;
    struct srtm_jpeg_ctx c;
    c.out = out_buf;
    c.cap = out_cap;
    c.pos = 0u;
    c.bitbuf = 0u;
    c.bitcnt = 0u;
    c.overflow = 0u;

    srtm_build_huff(&c.dc_y, SRTM_DC_Y_BITS, SRTM_DC_Y_VALS);
    srtm_build_huff(&c.ac_y, SRTM_AC_Y_BITS, SRTM_AC_Y_VALS);
    srtm_build_huff(&c.dc_c, SRTM_DC_C_BITS, SRTM_DC_C_VALS);
    srtm_build_huff(&c.ac_c, SRTM_AC_C_BITS, SRTM_AC_C_VALS);

    srtm_jp_be16(&c, 0xFFD8u);
    srtm_jp_be16(&c, 0xFFE0u);
    srtm_jp_be16(&c, 16u);
    srtm_jp_byte(&c, 'J'); srtm_jp_byte(&c, 'F'); srtm_jp_byte(&c, 'I');
    srtm_jp_byte(&c, 'F'); srtm_jp_byte(&c, 0u);
    srtm_jp_byte(&c, 1u);  srtm_jp_byte(&c, 1u);
    srtm_jp_byte(&c, 0u);
    srtm_jp_be16(&c, 1u);  srtm_jp_be16(&c, 1u);
    srtm_jp_byte(&c, 0u);  srtm_jp_byte(&c, 0u);

    srtm_jp_be16(&c, 0xFFDBu);
    srtm_jp_be16(&c, 67u);
    srtm_jp_byte(&c, 0u);
    for (sr_u32 i = 0u; i < 64u; i++) srtm_jp_byte(&c, SRTM_QT_Y[SRTM_ZIGZAG[i]]);

    srtm_jp_be16(&c, 0xFFDBu);
    srtm_jp_be16(&c, 67u);
    srtm_jp_byte(&c, 1u);
    for (sr_u32 i = 0u; i < 64u; i++) srtm_jp_byte(&c, SRTM_QT_C[SRTM_ZIGZAG[i]]);

    srtm_jp_be16(&c, 0xFFC0u);
    srtm_jp_be16(&c, 17u);
    srtm_jp_byte(&c, 8u);
    srtm_jp_be16(&c, (sr_u16)h);
    srtm_jp_be16(&c, (sr_u16)w);
    srtm_jp_byte(&c, 3u);
    srtm_jp_byte(&c, 1u); srtm_jp_byte(&c, 0x21u); srtm_jp_byte(&c, 0u);
    srtm_jp_byte(&c, 2u); srtm_jp_byte(&c, 0x11u); srtm_jp_byte(&c, 1u);
    srtm_jp_byte(&c, 3u); srtm_jp_byte(&c, 0x11u); srtm_jp_byte(&c, 1u);

    srtm_jp_emit_dht(&c, 0x00u, SRTM_DC_Y_BITS, SRTM_DC_Y_VALS, 12u);
    srtm_jp_emit_dht(&c, 0x10u, SRTM_AC_Y_BITS, SRTM_AC_Y_VALS, 162u);
    srtm_jp_emit_dht(&c, 0x01u, SRTM_DC_C_BITS, SRTM_DC_C_VALS, 12u);
    srtm_jp_emit_dht(&c, 0x11u, SRTM_AC_C_BITS, SRTM_AC_C_VALS, 162u);

    srtm_jp_be16(&c, 0xFFDAu);
    srtm_jp_be16(&c, 12u);
    srtm_jp_byte(&c, 3u);
    srtm_jp_byte(&c, 1u); srtm_jp_byte(&c, 0x00u);
    srtm_jp_byte(&c, 2u); srtm_jp_byte(&c, 0x11u);
    srtm_jp_byte(&c, 3u); srtm_jp_byte(&c, 0x11u);
    srtm_jp_byte(&c, 0u); srtm_jp_byte(&c, 63u); srtm_jp_byte(&c, 0u);

    sr_i32 prev_y = 0, prev_cb = 0, prev_cr = 0;
    sr_i32 y0[64], y1[64], cb[64], cr[64];
    sr_u32 stride = w * 2u;

    for (sr_u32 mcu_y = 0u; mcu_y < h; mcu_y += 8u) {
        for (sr_u32 mcu_x = 0u; mcu_x < w; mcu_x += 16u) {
            for (sr_u32 r = 0u; r < 8u; r++) {
                sr_u32 sy = (mcu_y + r < h) ? (mcu_y + r) : (h - 1u);
                const sr_u8 *row = uyvy + sy * stride;
                for (sr_u32 k = 0u; k < 8u; k++) {
                    sr_u32 sx0 = mcu_x + k * 2u;
                    if (sx0 + 1u >= w) sx0 = w - 2u;
                    const sr_u8 *mp = row + sx0 * 2u;
                    sr_i32 u_val  = (sr_i32)mp[0] - 128;
                    sr_i32 ya_val = (sr_i32)mp[1] - 128;
                    sr_i32 v_val  = (sr_i32)mp[2] - 128;
                    sr_i32 yb_val = (sr_i32)mp[3] - 128;
                    cb[r * 8u + k] = u_val;
                    cr[r * 8u + k] = v_val;
                    if (k < 4u) {
                        y0[r * 8u + k * 2u + 0u] = ya_val;
                        y0[r * 8u + k * 2u + 1u] = yb_val;
                    } else {
                        sr_u32 k2 = k - 4u;
                        y1[r * 8u + k2 * 2u + 0u] = ya_val;
                        y1[r * 8u + k2 * 2u + 1u] = yb_val;
                    }
                }
            }
            srtm_jp_encode_block(&c, y0, SRTM_QT_Y, &c.dc_y, &c.ac_y, &prev_y);
            srtm_jp_encode_block(&c, y1, SRTM_QT_Y, &c.dc_y, &c.ac_y, &prev_y);
            srtm_jp_encode_block(&c, cb, SRTM_QT_C, &c.dc_c, &c.ac_c, &prev_cb);
            srtm_jp_encode_block(&c, cr, SRTM_QT_C, &c.dc_c, &c.ac_c, &prev_cr);
            if (c.overflow) return 0u;
        }
    }

    srtm_jp_flush_bits(&c);
    srtm_jp_be16(&c, 0xFFD9u);
    return c.overflow ? 0u : c.pos;
}

/* =========================================================================
 * 4. Compact MPEG-TS 188-Byte Packetizer (PAT + PMT + PES for SRT UDP :9000)
 * ========================================================================= */

struct srtm_ts_mux {
    sr_u8 cc_pat;
    sr_u8 cc_pmt;
    sr_u8 cc_vid;
};

static inline sr_u32 srtm_mpeg_crc32(const sr_u8 *buf, sr_u32 len) {
    sr_u32 crc = 0xFFFFFFFFu;
    for (sr_u32 i = 0u; i < len; i++) {
        crc ^= ((sr_u32)buf[i] << 24u);
        for (sr_u32 b = 0u; b < 8u; b++) {
            if (crc & 0x80000000u) crc = (crc << 1u) ^ 0x04C11DB7u;
            else                   crc <<= 1u;
        }
    }
    return crc;
}

static inline void srtm_ts_emit_pat(sr_u8 pkt[SRTM_TS_PKT_LEN], sr_u8 *cc) {
    for (sr_u32 i = 0u; i < SRTM_TS_PKT_LEN; i++) pkt[i] = 0xFFu;
    pkt[0] = 0x47u;
    pkt[1] = 0x40u;
    pkt[2] = 0x00u;
    pkt[3] = (sr_u8)(0x10u | ((*cc) & 0x0Fu));
    *cc = (sr_u8)(((*cc) + 1u) & 0x0Fu);
    pkt[4] = 0x00u;
    sr_u8 *s = pkt + 5u;
    s[0]  = 0x00u;
    s[1]  = 0xB0u;
    s[2]  = 13u;
    s[3]  = 0x00u; s[4] = 0x01u;
    s[5]  = 0xC1u;
    s[6]  = 0x00u;
    s[7]  = 0x00u;
    s[8]  = 0x00u; s[9] = 0x01u;
    s[10] = (sr_u8)(0xE0u | ((SRTM_TS_PID_PMT >> 8u) & 0x1Fu));
    s[11] = (sr_u8)(SRTM_TS_PID_PMT & 0xFFu);
    sr_u32 crc = srtm_mpeg_crc32(s, 12u);
    s[12] = (sr_u8)(crc >> 24u);
    s[13] = (sr_u8)(crc >> 16u);
    s[14] = (sr_u8)(crc >> 8u);
    s[15] = (sr_u8)(crc & 0xFFu);
}

static inline void srtm_ts_emit_pmt(sr_u8 pkt[SRTM_TS_PKT_LEN], sr_u8 *cc) {
    for (sr_u32 i = 0u; i < SRTM_TS_PKT_LEN; i++) pkt[i] = 0xFFu;
    pkt[0] = 0x47u;
    pkt[1] = (sr_u8)(0x40u | ((SRTM_TS_PID_PMT >> 8u) & 0x1Fu));
    pkt[2] = (sr_u8)(SRTM_TS_PID_PMT & 0xFFu);
    pkt[3] = (sr_u8)(0x10u | ((*cc) & 0x0Fu));
    *cc = (sr_u8)(((*cc) + 1u) & 0x0Fu);
    pkt[4] = 0x00u;
    sr_u8 *s = pkt + 5u;
    s[0]  = 0x02u;
    s[1]  = 0xB0u;
    s[2]  = 18u;
    s[3]  = 0x00u; s[4] = 0x01u;
    s[5]  = 0xC1u;
    s[6]  = 0x00u; s[7] = 0x00u;
    s[8]  = (sr_u8)(0xE0u | ((SRTM_TS_PID_VID >> 8u) & 0x1Fu));
    s[9]  = (sr_u8)(SRTM_TS_PID_VID & 0xFFu);
    s[10] = 0xF0u; s[11] = 0x00u;
    s[12] = SRTM_TS_STREAM_PRIVATE;
    s[13] = (sr_u8)(0xE0u | ((SRTM_TS_PID_VID >> 8u) & 0x1Fu));
    s[14] = (sr_u8)(SRTM_TS_PID_VID & 0xFFu);
    s[15] = 0xF0u; s[16] = 0x00u;
    sr_u32 crc = srtm_mpeg_crc32(s, 17u);
    s[17] = (sr_u8)(crc >> 24u);
    s[18] = (sr_u8)(crc >> 16u);
    s[19] = (sr_u8)(crc >> 8u);
    s[20] = (sr_u8)(crc & 0xFFu);
}

static inline sr_u32 srtm_ts_pack_jpeg(struct srtm_ts_mux *mux,
                                       const sr_u8 *jpeg, sr_u32 jpeg_len,
                                       sr_u64 pts_90k,
                                       sr_u8 *ts_out, sr_u32 ts_cap) {
    if (!mux || !jpeg || jpeg_len == 0u || !ts_out || ts_cap < 3u * SRTM_TS_PKT_LEN) return 0u;
    sr_u32 pos = 0u;
    srtm_ts_emit_pat(ts_out + pos, &mux->cc_pat); pos += SRTM_TS_PKT_LEN;
    srtm_ts_emit_pmt(ts_out + pos, &mux->cc_pmt); pos += SRTM_TS_PKT_LEN;

    sr_u8 pes_hdr[14];
    pes_hdr[0]  = 0x00u; pes_hdr[1] = 0x00u; pes_hdr[2] = 0x01u; pes_hdr[3] = 0xE0u;
    sr_u32 pes_len = jpeg_len + 8u;
    if (pes_len > 0xFFFFu) pes_len = 0u;
    pes_hdr[4]  = (sr_u8)(pes_len >> 8u);
    pes_hdr[5]  = (sr_u8)(pes_len & 0xFFu);
    pes_hdr[6]  = 0x80u;
    pes_hdr[7]  = 0x80u;
    pes_hdr[8]  = 5u;
    pes_hdr[9]  = (sr_u8)(0x21u | (((pts_90k >> 30u) & 0x07ULL) << 1u));
    pes_hdr[10] = (sr_u8)((pts_90k >> 22u) & 0xFFULL);
    pes_hdr[11] = (sr_u8)(0x01u | (((pts_90k >> 15u) & 0x7FULL) << 1u));
    pes_hdr[12] = (sr_u8)((pts_90k >> 7u) & 0xFFULL);
    pes_hdr[13] = (sr_u8)(0x01u | ((pts_90k & 0x7FULL) << 1u));

    sr_u32 total = 14u + jpeg_len;
    sr_u32 off = 0u;
    sr_u32 first = 1u;
    while (off < total) {
        if (pos + SRTM_TS_PKT_LEN > ts_cap) return 0u;
        sr_u8 *pkt = ts_out + pos;
        sr_u32 rem = total - off;
        sr_u32 payload = (rem >= 184u) ? 184u : rem;
        sr_u32 stuff   = 184u - payload;
        pkt[0] = 0x47u;
        pkt[1] = (sr_u8)((first ? 0x40u : 0x00u) | ((SRTM_TS_PID_VID >> 8u) & 0x1Fu));
        pkt[2] = (sr_u8)(SRTM_TS_PID_VID & 0xFFu);
        if (stuff == 0u) {
            pkt[3] = (sr_u8)(0x10u | (mux->cc_vid & 0x0Fu));
        } else {
            pkt[3] = (sr_u8)(0x30u | (mux->cc_vid & 0x0Fu));
            pkt[4] = (sr_u8)(stuff - 1u);
            if (stuff >= 2u) {
                pkt[5] = 0x00u;
                for (sr_u32 s = 6u; s < 4u + stuff; s++) pkt[s] = 0xFFu;
            }
        }
        mux->cc_vid = (sr_u8)((mux->cc_vid + 1u) & 0x0Fu);
        sr_u8 *dst = pkt + 4u + stuff;
        for (sr_u32 k = 0u; k < payload; k++) {
            sr_u32 idx = off + k;
            dst[k] = (idx < 14u) ? pes_hdr[idx] : jpeg[idx - 14u];
        }
        off += payload;
        pos += SRTM_TS_PKT_LEN;
        first = 0u;
    }
    return pos;
}

/* =========================================================================
 * 5. Minimal Hardened HTTP/1.1 Parser & Strict-CSP Response Builders
 *    (Zero CDN, Zero JS/DOM Injection, Zero X-Forwarded-For Trust!)
 * ========================================================================= */

static inline char srtm_tolower(char c) {
    return (c >= 'A' && c <= 'Z') ? (char)(c + ('a' - 'A')) : c;
}

static inline int srtm_ci_prefix(const char *s, sr_u32 rem, const char *pfx) {
    sr_u32 i = 0u;
    while (pfx[i] != '\0') {
        if (i >= rem || srtm_tolower(s[i]) != srtm_tolower(pfx[i])) return 0;
        i++;
    }
    return 1;
}

static inline void srtm_copy_tok(char *dst, sr_u32 cap, const char *src, sr_u32 max_n) {
    sr_u32 i = 0u;
    while (i + 1u < cap && i < max_n) {
        char ch = src[i];
        if (ch == '\0' || ch == '\r' || ch == '\n' || ch == ' ' || ch == '\t' ||
            ch == ';' || ch == '&' || ch == '#') break;
        dst[i++] = ch;
    }
    dst[i] = '\0';
}

/* Parse bounded HTTP/1.1 request (<= SRTM_HTTP_BUF_CAP). Never trusts X-Forwarded-For. */
static inline int srtm_http_parse_req(const char *buf, sr_u32 len, struct srtm_http_req *req) {
    if (!buf || !req || len < 14u || len > SRTM_HTTP_BUF_CAP) return 0;
    req->method        = SRTM_HTTP_METH_OTHER;
    req->route         = SRTM_ROUTE_NOT_FOUND;
    req->has_pin       = 0u;
    req->has_cookie    = 0u;
    req->pin_val[0]    = '\0';
    req->cookie_val[0] = '\0';
    req->body_off      = len;
    req->body_len      = 0u;

    sr_u32 line_end = 0u;
    while (line_end + 1u < len && !(buf[line_end] == '\r' && buf[line_end + 1u] == '\n')) line_end++;
    if (line_end + 1u >= len) return 0;

    sr_u32 p = 0u;
    if (line_end > 4u && buf[0] == 'G' && buf[1] == 'E' && buf[2] == 'T' && buf[3] == ' ') {
        req->method = SRTM_HTTP_METH_GET; p = 4u;
    } else if (line_end > 5u && buf[0] == 'P' && buf[1] == 'O' && buf[2] == 'S' && buf[3] == 'T' && buf[4] == ' ') {
        req->method = SRTM_HTTP_METH_POST; p = 5u;
    } else if (line_end > 5u && buf[0] == 'H' && buf[1] == 'E' && buf[2] == 'A' && buf[3] == 'D' && buf[4] == ' ') {
        req->method = SRTM_HTTP_METH_HEAD; p = 5u;
    } else {
        return 1;
    }

    sr_u32 uri_start = p;
    while (p < line_end && buf[p] != ' ') p++;
    sr_u32 uri_len = p - uri_start;
    if (uri_len == 0u || buf[uri_start] != '/') return 0;

    sr_u32 qpos = uri_start;
    while (qpos < uri_start + uri_len && buf[qpos] != '?') qpos++;
    sr_u32 path_len = qpos - uri_start;
    const char *path = buf + uri_start;

    if (path_len == 1u && path[0] == '/') {
        req->route = SRTM_ROUTE_INDEX;
    } else if (path_len == 7u && srtm_ci_prefix(path, path_len, "/stream")) {
        req->route = SRTM_ROUTE_STREAM;
    } else if (path_len == 9u && srtm_ci_prefix(path, path_len, "/api/auth")) {
        req->route = SRTM_ROUTE_AUTH;
    } else if (path_len == 11u && srtm_ci_prefix(path, path_len, "/api/status")) {
        req->route = SRTM_ROUTE_STATUS;
    }

    if (qpos < uri_start + uri_len) {
        sr_u32 q = qpos + 1u;
        sr_u32 qend = uri_start + uri_len;
        while (q < qend) {
            if (srtm_ci_prefix(buf + q, qend - q, "pin=")) {
                srtm_copy_tok(req->pin_val, (sr_u32)sizeof(req->pin_val), buf + q + 4u, qend - (q + 4u));
                req->has_pin = 1u;
                break;
            }
            while (q < qend && buf[q] != '&') q++;
            if (q < qend) q++;
        }
    }

    sr_u32 h = line_end + 2u;
    while (h + 1u < len) {
        if (buf[h] == '\r' && buf[h + 1u] == '\n') {
            req->body_off = h + 2u;
            req->body_len = (len > req->body_off) ? (len - req->body_off) : 0u;
            break;
        }
        sr_u32 hend = h;
        while (hend + 1u < len && !(buf[hend] == '\r' && buf[hend + 1u] == '\n')) hend++;
        sr_u32 hlen = hend - h;

        if (srtm_ci_prefix(buf + h, hlen, "x-stream-pin:")) {
            sr_u32 v = h + 13u;
            while (v < hend && (buf[v] == ' ' || buf[v] == '\t')) v++;
            srtm_copy_tok(req->pin_val, (sr_u32)sizeof(req->pin_val), buf + v, hend - v);
            req->has_pin = 1u;
        } else if (srtm_ci_prefix(buf + h, hlen, "cookie:")) {
            sr_u32 v = h + 7u;
            while (v < hend) {
                while (v < hend && (buf[v] == ' ' || buf[v] == '\t' || buf[v] == ';')) v++;
                if (srtm_ci_prefix(buf + v, hend - v, "srtmon_sess=")) {
                    srtm_copy_tok(req->cookie_val, (sr_u32)sizeof(req->cookie_val),
                                  buf + v + 12u, hend - (v + 12u));
                    req->has_cookie = 1u;
                    break;
                }
                while (v < hend && buf[v] != ';') v++;
            }
        }
        h = (hend + 2u <= len) ? (hend + 2u) : len;
    }

    if (!req->has_pin && req->method == SRTM_HTTP_METH_POST && req->body_len >= 4u) {
        const char *b = buf + req->body_off;
        sr_u32 bl = req->body_len;
        for (sr_u32 i = 0u; i + 4u <= bl; i++) {
            if ((i == 0u || b[i - 1u] == '&') && srtm_ci_prefix(b + i, bl - i, "pin=")) {
                srtm_copy_tok(req->pin_val, (sr_u32)sizeof(req->pin_val), b + i + 4u, bl - (i + 4u));
                req->has_pin = 1u;
                break;
            }
        }
    }
    return 1;
}

static inline sr_u32 srtm_http_build_stream_hdr(char *out, sr_u32 cap) {
    static const char k_hdr[] =
        "HTTP/1.1 200 OK\r\n"
        "Content-Type: multipart/x-mixed-replace; boundary=srtmonframe\r\n"
        "Content-Security-Policy: default-src 'none'; sandbox\r\n"
        "X-Content-Type-Options: nosniff\r\n"
        "X-Frame-Options: DENY\r\n"
        "Referrer-Policy: no-referrer\r\n"
        "Cache-Control: no-store, no-cache, must-revalidate\r\n"
        "Pragma: no-cache\r\n"
        "Connection: close\r\n\r\n";
    return srtm_append_cstr(out, cap, 0u, k_hdr);
}

static inline sr_u32 srtm_http_build_frame_part_hdr(char *out, sr_u32 cap, sr_u32 jpeg_len) {
    sr_u32 p = 0u;
    p = srtm_append_cstr(out, cap, p, "--srtmonframe\r\nContent-Type: image/jpeg\r\nContent-Length: ");
    p += srtm_fmt_u32_dec(out + p, (p < cap) ? (cap - p) : 0u, jpeg_len);
    p = srtm_append_cstr(out, cap, p, "\r\n\r\n");
    return p;
}

static inline sr_u32 srtm_http_build_simple_resp(char *out, sr_u32 cap,
                                                 const char *status,
                                                 const char *ctype,
                                                 const char *extra_hdr,
                                                 const char *body) {
    sr_u32 blen = srtm_strlen(body);
    sr_u32 p = 0u;
    p = srtm_append_cstr(out, cap, p, "HTTP/1.1 ");
    p = srtm_append_cstr(out, cap, p, status);
    p = srtm_append_cstr(out, cap, p, "\r\nContent-Type: ");
    p = srtm_append_cstr(out, cap, p, ctype);
    p = srtm_append_cstr(out, cap, p,
        "\r\nContent-Security-Policy: default-src 'none'; sandbox\r\n"
        "X-Content-Type-Options: nosniff\r\n"
        "X-Frame-Options: DENY\r\n"
        "Referrer-Policy: no-referrer\r\n"
        "Cache-Control: no-store\r\n");
    if (extra_hdr && extra_hdr[0] != '\0') {
        p = srtm_append_cstr(out, cap, p, extra_hdr);
    }
    p = srtm_append_cstr(out, cap, p, "Content-Length: ");
    p += srtm_fmt_u32_dec(out + p, (p < cap) ? (cap - p) : 0u, blen);
    p = srtm_append_cstr(out, cap, p, "\r\nConnection: close\r\n\r\n");
    p = srtm_append_cstr(out, cap, p, body);
    return p;
}

static inline sr_u32 srtm_http_build_index_html(char *out, sr_u32 cap, int authed) {
    static const char k_body_login[] =
        "<!doctype html><html><head><meta charset=utf-8><meta name=viewport content='width=device-width,initial-scale=1'>"
        "<title>a7C II Director Monitor</title>"
        "<style>body{margin:0;background:#111;color:#eee;font-family:system-ui,sans-serif;display:grid;place-items:center;min-height:100vh}"
        "form{background:#1c1c1e;padding:24px;border-radius:12px;border:1px solid #333;text-align:center}"
        "input{font-size:20px;letter-spacing:4px;width:150px;text-align:center;padding:8px;border-radius:8px;border:1px solid #555;background:#000;color:#fff}"
        "button{margin-left:8px;font-size:16px;padding:9px 16px;border-radius:8px;border:0;background:#10c890;color:#000;font-weight:700}</style>"
        "</head><body><form method=POST action=/api/auth><h2>Director Monitor</h2>"
        "<p>Enter 6-digit camera PIN</p>"
        "<input name=pin inputmode=numeric maxlength=6 autocomplete=off required>"
        "<button type=submit>Unlock</button></form></body></html>";
    static const char k_body_live[] =
        "<!doctype html><html><head><meta charset=utf-8><meta name=viewport content='width=device-width,initial-scale=1'>"
        "<title>a7C II Live Monitor</title>"
        "<style>body{margin:0;background:#000;display:grid;place-items:center;min-height:100vh}"
        "img{max-width:100vw;max-height:100vh;width:auto;height:auto;object-fit:contain}</style>"
        "</head><body><img src=/stream alt='a7C II Live Feed'></body></html>";

    const char *body = authed ? k_body_live : k_body_login;
    sr_u32 blen = srtm_strlen(body);
    sr_u32 p = 0u;
    p = srtm_append_cstr(out, cap, p,
        "HTTP/1.1 200 OK\r\n"
        "Content-Type: text/html; charset=utf-8\r\n"
        "Content-Security-Policy: default-src 'none'; img-src 'self'; style-src 'unsafe-inline'; form-action 'self'; frame-ancestors 'none'\r\n"
        "X-Content-Type-Options: nosniff\r\n"
        "X-Frame-Options: DENY\r\n"
        "Referrer-Policy: no-referrer\r\n"
        "Cache-Control: no-store\r\n"
        "Content-Length: ");
    p += srtm_fmt_u32_dec(out + p, (p < cap) ? (cap - p) : 0u, blen);
    p = srtm_append_cstr(out, cap, p, "\r\nConnection: close\r\n\r\n");
    p = srtm_append_cstr(out, cap, p, body);
    return p;
}

static inline sr_u32 srtm_http_build_auth_ok_redirect(char *out, sr_u32 cap, const char *sess_tok) {
    char hdr[160];
    sr_u32 hp = 0u;
    hp = srtm_append_cstr(hdr, (sr_u32)sizeof(hdr), hp, "Set-Cookie: srtmon_sess=");
    hp = srtm_append_cstr(hdr, (sr_u32)sizeof(hdr), hp, sess_tok ? sess_tok : "");
    hp = srtm_append_cstr(hdr, (sr_u32)sizeof(hdr), hp, "; Path=/; HttpOnly; SameSite=Strict\r\nLocation: /\r\n");
    return srtm_http_build_simple_resp(out, cap, "303 See Other", "text/plain; charset=utf-8", hdr, "OK");
}

/* =========================================================================
 * Compact Freestanding ISO/IEC 18004 QR V1..V3 Byte-Mode EC-L Encoder
 * Packs row-major 1-bit dark modules directly into natv_card.qr_bits[144].
 * Returns dim (21, 25, or 29) on success, or 0 on error. (0 libc, 0 FP)
 * ========================================================================= */
static inline sr_u8 srtm_qr_gf_mul(sr_u8 a, sr_u8 b) {
    sr_u8 r = 0u;
    for (sr_u32 i = 0u; i < 8u; ++i) {
        if (b & 1u) r ^= a;
        sr_u8 hi = (sr_u8)(a & 0x80u);
        a = (sr_u8)(a << 1u);
        if (hi) a ^= 0x1Du;
        b >>= 1u;
    }
    return r;
}

static inline void srtm_qr_set_bit(sr_u8 bits[144], sr_u32 dim, sr_u32 x, sr_u32 y) {
    sr_u32 idx = y * dim + x;
    sr_u32 bi  = idx >> 3u;
    if (bi < 144u) bits[bi] = (sr_u8)(bits[bi] | (sr_u8)(1u << (idx & 7u)));
}

static inline int srtm_qr_is_func(sr_u32 ver, sr_u32 dim, sr_u32 r, sr_u32 c) {
    if ((r <= 8u && c <= 8u) || (r <= 8u && c >= dim - 8u) || (r >= dim - 8u && c <= 8u)) return 1;
    if (r == 6u || c == 6u) return 1;
    if (ver >= 2u) {
        sr_u32 ac = (ver == 2u) ? 18u : 22u;
        if (r + 2u >= ac && r <= ac + 2u && c + 2u >= ac && c <= ac + 2u) return 1;
    }
    return 0;
}

static inline sr_u32 srtm_encode_natv_qr(const char *text, sr_u32 len, sr_u8 bits_out[144]) {
    if (!bits_out) return 0u;
    for (sr_u32 i = 0u; i < 144u; ++i) bits_out[i] = 0u;
    if (!text || len == 0u || len > 53u) return 0u;

    sr_u32 ver, dim, data_cw, ec_len;
    if (len <= 17u)      { ver = 1u; dim = 21u; data_cw = 19u; ec_len =  7u; }
    else if (len <= 32u) { ver = 2u; dim = 25u; data_cw = 34u; ec_len = 10u; }
    else                 { ver = 3u; dim = 29u; data_cw = 55u; ec_len = 15u; }

    sr_u8 cw[70];
    for (sr_u32 i = 0u; i < 70u; ++i) cw[i] = 0u;
    cw[0] = (sr_u8)(0x40u | ((len >> 4u) & 0x0Fu));
    sr_u8 prev_lo = (sr_u8)(len & 0x0Fu);
    for (sr_u32 i = 0u; i < len; ++i) {
        sr_u8 b = (sr_u8)text[i];
        cw[i + 1u] = (sr_u8)((prev_lo << 4u) | (b >> 4u));
        prev_lo    = (sr_u8)(b & 0x0Fu);
    }
    cw[len + 1u] = (sr_u8)(prev_lo << 4u);
    sr_u32 pos = len + 2u, flip = 0u;
    while (pos < data_cw) {
        cw[pos++] = (flip == 0u) ? 0xECu : 0x11u;
        flip ^= 1u;
    }

    sr_u8 gen[16];
    for (sr_u32 i = 0u; i < 16u; ++i) gen[i] = 0u;
    gen[0] = 1u;
    sr_u8 root = 1u;
    for (sr_u32 i = 0u; i < ec_len; ++i) {
        for (sr_u32 j = i + 1u; j > 0u; --j) {
            gen[j] = (sr_u8)(gen[j - 1u] ^ srtm_qr_gf_mul(gen[j], root));
        }
        gen[0] = srtm_qr_gf_mul(gen[0], root);
        root = srtm_qr_gf_mul(root, 2u);
    }
    sr_u8 *ecc = cw + data_cw;
    for (sr_u32 i = 0u; i < data_cw; ++i) {
        sr_u8 fac = (sr_u8)(cw[i] ^ ecc[0]);
        for (sr_u32 j = 0u; j + 1u < ec_len; ++j) {
            ecc[j] = (sr_u8)(ecc[j + 1u] ^ srtm_qr_gf_mul(gen[ec_len - 1u - j], fac));
        }
        ecc[ec_len - 1u] = srtm_qr_gf_mul(gen[0], fac);
    }

    sr_u32 fpos[3][2] = { { 0u, 0u }, { 0u, dim - 7u }, { dim - 7u, 0u } };
    for (sr_u32 k = 0u; k < 3u; ++k) {
        for (sr_u32 dr = 0u; dr < 7u; ++dr) {
            for (sr_u32 dc = 0u; dc < 7u; ++dc) {
                if (dr == 0u || dr == 6u || dc == 0u || dc == 6u ||
                    (dr >= 2u && dr <= 4u && dc >= 2u && dc <= 4u)) {
                    srtm_qr_set_bit(bits_out, dim, fpos[k][1] + dc, fpos[k][0] + dr);
                }
            }
        }
    }
    for (sr_u32 i = 8u; i < dim - 8u; ++i) {
        if ((i & 1u) == 0u) {
            srtm_qr_set_bit(bits_out, dim, i, 6u);
            srtm_qr_set_bit(bits_out, dim, 6u, i);
        }
    }
    if (ver >= 2u) {
        sr_u32 ac = (ver == 2u) ? 18u : 22u;
        for (sr_i32 dr = -2; dr <= 2; ++dr) {
            for (sr_i32 dc = -2; dc <= 2; ++dc) {
                if (dr == -2 || dr == 2 || dc == -2 || dc == 2 || (dr == 0 && dc == 0)) {
                    srtm_qr_set_bit(bits_out, dim, (sr_u32)((sr_i32)ac + dc), (sr_u32)((sr_i32)ac + dr));
                }
            }
        }
    }
    srtm_qr_set_bit(bits_out, dim, 8u, dim - 8u);

    static const sr_u8 r1[15] = { 8u,8u,8u,8u,8u,8u,8u,8u, 7u,5u,4u,3u,2u,1u,0u };
    static const sr_u8 c1[15] = { 0u,1u,2u,3u,4u,5u,7u,8u, 8u,8u,8u,8u,8u,8u,8u };
    const sr_u32 fmt15 = 0x77C4u;
    for (sr_u32 i = 0u; i < 15u; ++i) {
        if ((fmt15 >> (14u - i)) & 1u) srtm_qr_set_bit(bits_out, dim, (sr_u32)c1[i], (sr_u32)r1[i]);
    }
    for (sr_u32 i = 0u; i < 7u; ++i) {
        if ((fmt15 >> (14u - i)) & 1u) srtm_qr_set_bit(bits_out, dim, 8u, dim - 1u - i);
    }
    for (sr_u32 i = 0u; i < 8u; ++i) {
        if ((fmt15 >> (7u - i)) & 1u) srtm_qr_set_bit(bits_out, dim, dim - 8u + i, 8u);
    }

    sr_u32 total_bits = (data_cw + ec_len) * 8u;
    sr_u32 bi = 0u;
    int upward = 1;
    for (sr_i32 col = (sr_i32)dim - 1; col >= 0; col -= 2) {
        if (col == 6) col--;
        for (sr_u32 step = 0u; step < dim; ++step) {
            sr_u32 r = upward ? (dim - 1u - step) : step;
            for (sr_u32 dc = 0u; dc < 2u; ++dc) {
                sr_u32 c = (sr_u32)col - dc;
                if (srtm_qr_is_func(ver, dim, r, c)) continue;
                sr_u8 bit = 0u;
                if (bi < total_bits) {
                    bit = (sr_u8)((cw[bi >> 3u] >> (7u - (bi & 7u))) & 1u);
                    bi++;
                }
                if (((r + c) & 1u) == 0u) bit ^= 1u;
                if (bit) srtm_qr_set_bit(bits_out, dim, c, r);
            }
        }
        upward ^= 1;
    }
    return dim;
}

#endif /* WAVE39_SRT_STREAM_CORE_H */
