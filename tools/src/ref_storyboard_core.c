/*
 * ref_storyboard_core.c — Wave 32 Breakthrough #2:
 *                         SD-Card External Storyboard / Movie-Frame Reference Ghost Importer
 * Target: Sony ILCE-7CM2 (a7C II, Firmware Ver. 2.01) — ARMv8.0-A Cortex-A53
 *
 * Pure freestanding C11 integer implementation:
 *   - 0 FP/SIMD instructions, 0 libc, 0 libm, 0 malloc, 0 mutable globals, 0 NVRAM.
 */
#include "ref_storyboard_core.h"

/* =========================================================================
 * 1. Compact IEEE 802.3 CRC-32 (Half-Byte / Nibble LUT = 64 B .rodata)
 * ========================================================================= */
static const uint32_t k_ref_crc32_nib[16] = {
    0x00000000u, 0x1DB71064u, 0x3B6E20C8u, 0x26D930ACu,
    0x76DC4190u, 0x6B6B51F4u, 0x4DB26158u, 0x5005713Cu,
    0xEDB88320u, 0xF00F9344u, 0xD6D6A3E8u, 0xCB61B38Cu,
    0x9B64C2B0u, 0x86D3D2D4u, 0xA00AE278u, 0xBDBDF21Cu
};

uint32_t ref_crc32_update(uint32_t crc_state, const uint8_t *data, uint32_t len) {
    uint32_t c = crc_state;
    if (!data) return c;
    for (uint32_t i = 0u; i < len; ++i) {
        c ^= (uint32_t)data[i];
        c = (c >> 4u) ^ k_ref_crc32_nib[c & 0x0Fu];
        c = (c >> 4u) ^ k_ref_crc32_nib[c & 0x0Fu];
    }
    return c;
}

uint32_t ref_crc32_final(uint32_t crc_state) {
    return crc_state ^ 0xFFFFFFFFu;
}

uint32_t ref_crc32(const uint8_t *data, uint32_t len) {
    return ref_crc32_final(ref_crc32_update(0xFFFFFFFFu, data, len));
}

/* =========================================================================
 * 2. Little-Endian Serialization & Header Validation
 * ========================================================================= */
static uint16_t ref_rd16(const uint8_t *p) {
    return (uint16_t)((uint16_t)p[0] | ((uint16_t)p[1] << 8u));
}

static uint32_t ref_rd32(const uint8_t *p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8u) |
           ((uint32_t)p[2] << 16u) | ((uint32_t)p[3] << 24u);
}

static void ref_wr16(uint8_t *p, uint16_t v) {
    p[0] = (uint8_t)(v & 0xFFu);
    p[1] = (uint8_t)((v >> 8u) & 0xFFu);
}

static void ref_wr32(uint8_t *p, uint32_t v) {
    p[0] = (uint8_t)(v & 0xFFu);
    p[1] = (uint8_t)((v >> 8u) & 0xFFu);
    p[2] = (uint8_t)((v >> 16u) & 0xFFu);
    p[3] = (uint8_t)((v >> 24u) & 0xFFu);
}

static uint32_t ref_compute_hdr_crc(const uint8_t raw[REF_CLGR_HDR_BYTES]) {
    uint32_t c = 0xFFFFFFFFu;
    c = ref_crc32_update(c, raw, 20u);        /* [0x00..0x13] */
    c = ref_crc32_update(c, raw + 24u, 8u);   /* [0x18..0x1F] */
    return ref_crc32_final(c);
}

uint32_t ref_expected_payload_bytes(uint16_t format, uint16_t width, uint16_t height) {
    if (format == (uint16_t)REF_FMT_RGBA4444_320x180) {
        return (width == 320u && height == 180u) ? (320u * 180u * 2u) : 0u;
    }
    if (format == (uint16_t)REF_FMT_LUMA8_320x180) {
        return (width == 320u && height == 180u) ? (320u * 180u) : 0u;
    }
    if (format == (uint16_t)REF_FMT_EDGE4_640x360) {
        return (width == 640u && height == 360u) ? (640u * 360u / 2u) : 0u;
    }
    if (format == (uint16_t)REF_FMT_LUMA4_640x360) {
        return (width == 640u && height == 360u) ? (640u * 360u / 2u) : 0u;
    }
    return 0u;
}

static void ref_sanitize_title(const char src[8], char dst[8]) {
    uint32_t p = 0u;
    for (uint32_t i = 0u; i < 7u; ++i) {
        char c = src[i];
        if (c == '\0') break;
        if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
            (c >= '0' && c <= '9') || c == '_' || c == '-' || c == ' ') {
            dst[p++] = c;
        }
    }
    while (p < 8u) dst[p++] = '\0';
}

static void ref_zero_bytes(uint8_t *dst, uint32_t n) {
    volatile uint8_t *p = dst;
    for (uint32_t i = 0u; i < n; ++i) p[i] = 0u;
}

ref_err_t ref_pack_header(const ref_clgr_hdr_t *hdr, uint8_t out_32b[REF_CLGR_HDR_BYTES]) {
    if (!hdr || !out_32b) return REF_ERR_NULL;
    if (hdr->magic != REF_CLGR_MAGIC) return REF_ERR_BAD_MAGIC;
    if (hdr->version != REF_CLGR_VERSION) return REF_ERR_BAD_VERSION;
    if (hdr->format > (uint16_t)REF_FMT_LUMA4_640x360) return REF_ERR_BAD_FORMAT;
    uint32_t exp_pay = ref_expected_payload_bytes(hdr->format, hdr->width, hdr->height);
    if (exp_pay == 0u) return REF_ERR_BAD_DIMS;
    if (hdr->payload_bytes != exp_pay || hdr->payload_bytes > REF_CLGR_MAX_PAYLOAD) {
        return REF_ERR_OVERSIZED;
    }

    ref_zero_bytes(out_32b, REF_CLGR_HDR_BYTES);
    ref_wr32(out_32b + 0x00u, hdr->magic);
    ref_wr16(out_32b + 0x04u, hdr->version);
    ref_wr16(out_32b + 0x06u, hdr->format);
    ref_wr16(out_32b + 0x08u, hdr->width);
    ref_wr16(out_32b + 0x0Au, hdr->height);
    ref_wr32(out_32b + 0x0Cu, hdr->payload_bytes);
    ref_wr32(out_32b + 0x10u, hdr->payload_crc32);

    char clean_title[8];
    ref_sanitize_title(hdr->title, clean_title);
    for (uint32_t i = 0u; i < 8u; ++i) out_32b[0x18u + i] = (uint8_t)clean_title[i];

    uint32_t hcrc = ref_compute_hdr_crc(out_32b);
    ref_wr32(out_32b + 0x14u, hcrc);
    return REF_ERR_OK;
}

/* =========================================================================
 * 3. Strict Path & Filename Traversal Guards (0 M4ROOT, 0 '..')
 * ========================================================================= */
int ref_validate_rel_filename(const char *name) {
    if (!name || name[0] == '\0') return 0;
    uint32_t len = 0u;
    uint32_t dot_pos = 0xFFFFFFFFu;
    while (name[len] != '\0') {
        char c = name[len];
        if (len >= 32u) return 0;
        if (c == '/' || c == '\\' || c == ':' || (uint8_t)c < 0x20u || (uint8_t)c >= 0x7Fu) {
            return 0;
        }
        if (c == '.') {
            if (len == 0u || (len > 0u && name[len - 1u] == '.')) return 0; /* rejects '.' / '..' */
            dot_pos = len;
        } else {
            int ok = ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
                      (c >= '0' && c <= '9') || c == '_' || c == '-');
            if (!ok) return 0;
        }
        len++;
    }
    if (dot_pos == 0xFFFFFFFFu || len != dot_pos + 4u) return 0;
    char e1 = name[dot_pos + 1u];
    char e2 = name[dot_pos + 2u];
    char e3 = name[dot_pos + 3u];
    if ((e1 != 'C' && e1 != 'c') || (e2 != 'L' && e2 != 'l') || (e3 != 'G' && e3 != 'g')) {
        return 0;
    }
    return 1;
}

static int ref_path_contains_traversal(const char *s) {
    if (!s || s[0] == '\0') return 1;
    for (uint32_t i = 0u; s[i] != '\0'; ++i) {
        uint8_t c = (uint8_t)s[i];
        if (c < 0x20u || c >= 0x7Fu || c == '\\') return 1;
        if (s[i] == '.' && s[i + 1u] == '.') return 1;
    }
    return 0;
}

ref_err_t ref_format_slot_path(uint32_t slot, const char *sd_root, char out_path[128]) {
    if (!out_path) return REF_ERR_NULL;
    out_path[0] = '\0';
    if (slot < REF_SLOT_MIN || slot > REF_SLOT_MAX) return REF_ERR_BAD_SLOT;
    const char *root = sd_root ? sd_root : "/mnt/sd";
    if (ref_path_contains_traversal(root)) return REF_ERR_BAD_PATH;

    uint32_t rlen = 0u;
    while (root[rlen] != '\0' && rlen < 64u) rlen++;
    if (rlen == 0u || rlen >= 64u) return REF_ERR_BAD_PATH;
    while (rlen > 1u && root[rlen - 1u] == '/') rlen--;

    static const char suffix[] = "/PRIVATE/CINEMALAB/REF_0";
    uint32_t p = 0u;
    for (uint32_t i = 0u; i < rlen && p + 1u < 128u; ++i) out_path[p++] = root[i];
    for (uint32_t i = 0u; suffix[i] != '\0' && p + 1u < 128u; ++i) out_path[p++] = suffix[i];
    if (p + 6u >= 128u) return REF_ERR_BAD_PATH;
    out_path[p++] = (char)('0' + slot);
    out_path[p++] = '.';
    out_path[p++] = 'C';
    out_path[p++] = 'L';
    out_path[p++] = 'G';
    out_path[p]   = '\0';
    return REF_ERR_OK;
}

/* =========================================================================
 * 4. Pure C Streaming '.CLGR' Loader (0 malloc, incremental CRC-32)
 * ========================================================================= */
void ref_stream_init(ref_storyboard_ctx_t *ctx) {
    if (!ctx) return;
    ctx->loaded      = 0u;
    ctx->slot        = 0u;
    ctx->hdr_pos     = 0u;
    ctx->pay_pos     = 0u;
    ctx->running_crc = 0xFFFFFFFFu;
    ctx->last_err    = (uint32_t)REF_ERR_OK;
    ref_zero_bytes(ctx->hdr_raw, REF_CLGR_HDR_BYTES);
    ref_zero_bytes((uint8_t *)&ctx->hdr, (uint32_t)sizeof(ctx->hdr));
}

static ref_err_t ref_parse_header_raw(ref_storyboard_ctx_t *ctx) {
    const uint8_t *r = ctx->hdr_raw;
    uint32_t magic   = ref_rd32(r + 0x00u);
    uint16_t ver     = ref_rd16(r + 0x04u);
    uint16_t fmt     = ref_rd16(r + 0x06u);
    uint16_t w       = ref_rd16(r + 0x08u);
    uint16_t h       = ref_rd16(r + 0x0Au);
    uint32_t pbytes  = ref_rd32(r + 0x0Cu);
    uint32_t pcrc    = ref_rd32(r + 0x10u);
    uint32_t hcrc    = ref_rd32(r + 0x14u);

    if (magic != REF_CLGR_MAGIC) return REF_ERR_BAD_MAGIC;
    if (ver != REF_CLGR_VERSION) return REF_ERR_BAD_VERSION;
    if (fmt > (uint16_t)REF_FMT_LUMA4_640x360) return REF_ERR_BAD_FORMAT;

    uint32_t exp_pay = ref_expected_payload_bytes(fmt, w, h);
    if (exp_pay == 0u) return REF_ERR_BAD_DIMS;
    if (pbytes != exp_pay || pbytes > REF_CLGR_MAX_PAYLOAD) return REF_ERR_OVERSIZED;

    uint32_t calc_hcrc = ref_compute_hdr_crc(r);
    if (calc_hcrc != hcrc) return REF_ERR_HEADER_CRC;

    ctx->hdr.magic         = magic;
    ctx->hdr.version       = ver;
    ctx->hdr.format        = fmt;
    ctx->hdr.width         = w;
    ctx->hdr.height        = h;
    ctx->hdr.payload_bytes = pbytes;
    ctx->hdr.payload_crc32 = pcrc;
    ctx->hdr.header_crc32  = hcrc;
    ref_sanitize_title((const char *)(r + 0x18u), ctx->hdr.title);
    return REF_ERR_OK;
}

ref_err_t ref_stream_feed(ref_storyboard_ctx_t *ctx, const uint8_t *chunk, uint32_t len) {
    if (!ctx) return REF_ERR_NULL;
    if (len == 0u) return (ref_err_t)ctx->last_err;
    if (!chunk) {
        ctx->last_err = (uint32_t)REF_ERR_NULL;
        return REF_ERR_NULL;
    }
    if (ctx->last_err != (uint32_t)REF_ERR_OK) return (ref_err_t)ctx->last_err;

    uint32_t off = 0u;
    if (ctx->hdr_pos < REF_CLGR_HDR_BYTES) {
        uint32_t need = REF_CLGR_HDR_BYTES - ctx->hdr_pos;
        uint32_t take = (len < need) ? len : need;
        for (uint32_t i = 0u; i < take; ++i) {
            ctx->hdr_raw[ctx->hdr_pos + i] = chunk[i];
        }
        ctx->hdr_pos += take;
        off += take;
        if (ctx->hdr_pos == REF_CLGR_HDR_BYTES) {
            ref_err_t herr = ref_parse_header_raw(ctx);
            if (herr != REF_ERR_OK) {
                ctx->last_err = (uint32_t)herr;
                return herr;
            }
        }
    }

    if (off < len) {
        uint32_t rem = len - off;
        if (ctx->pay_pos + rem > ctx->hdr.payload_bytes ||
            ctx->pay_pos + rem > REF_CLGR_MAX_PAYLOAD) {
            ctx->last_err = (uint32_t)REF_ERR_OVERSIZED;
            return REF_ERR_OVERSIZED;
        }
        const uint8_t *src = chunk + off;
        uint8_t *dst = ctx->payload + ctx->pay_pos;
        for (uint32_t i = 0u; i < rem; ++i) dst[i] = src[i];
        ctx->running_crc = ref_crc32_update(ctx->running_crc, src, rem);
        ctx->pay_pos += rem;
    }
    return REF_ERR_OK;
}

ref_err_t ref_stream_finish(ref_storyboard_ctx_t *ctx) {
    if (!ctx) return REF_ERR_NULL;
    if (ctx->last_err != (uint32_t)REF_ERR_OK) return (ref_err_t)ctx->last_err;
    if (ctx->hdr_pos < REF_CLGR_HDR_BYTES || ctx->pay_pos < ctx->hdr.payload_bytes) {
        ctx->last_err = (uint32_t)REF_ERR_TRUNCATED;
        return REF_ERR_TRUNCATED;
    }
    uint32_t calc_crc = ref_crc32_final(ctx->running_crc);
    if (calc_crc != ctx->hdr.payload_crc32) {
        ctx->last_err = (uint32_t)REF_ERR_PAYLOAD_CRC;
        return REF_ERR_PAYLOAD_CRC;
    }
    ctx->loaded = 1u;
    return REF_ERR_OK;
}

ref_err_t ref_load_buffer(ref_storyboard_ctx_t *ctx, const uint8_t *buf, uint32_t len) {
    if (!ctx || !buf) return REF_ERR_NULL;
    ref_stream_init(ctx);
    if (len > REF_CLGR_MAX_FILE_BYTES) {
        ctx->last_err = (uint32_t)REF_ERR_OVERSIZED;
        return REF_ERR_OVERSIZED;
    }
    ref_err_t err = ref_stream_feed(ctx, buf, len);
    if (err != REF_ERR_OK) return err;
    return ref_stream_finish(ctx);
}

#if defined(__aarch64__) && !defined(HOST_TEST)
static inline long ref_sc1(long n, long a) {
    register long x8 __asm__("x8") = n, x0 __asm__("x0") = a;
    __asm__ volatile("svc #0" : "+r"(x0) : "r"(x8) : "memory", "cc");
    return x0;
}
static inline long ref_sc3(long n, long a, long b, long c) {
    register long x8 __asm__("x8") = n, x0 __asm__("x0") = a, x1 __asm__("x1") = b, x2 __asm__("x2") = c;
    __asm__ volatile("svc #0" : "+r"(x0) : "r"(x8), "r"(x1), "r"(x2) : "memory", "cc");
    return x0;
}

ref_err_t ref_load_sd_slot_a64(ref_storyboard_ctx_t *ctx, uint32_t slot) {
    if (!ctx) return REF_ERR_NULL;
    if (slot < REF_SLOT_MIN || slot > REF_SLOT_MAX) return REF_ERR_BAD_SLOT;
    static const char d0[] = "/mnt/sd/PRIVATE/CINEMALAB";
    static const char d1[] = "/mnt/sd0/PRIVATE/CINEMALAB";
    static const char r0[] = "/mnt/sd";
    static const char r1[] = "/mnt/sd0";

    const char *root = 0;
    long dfd = ref_sc3(REF_A64_NR_OPENAT, REF_A64_AT_FDCWD, (long)d0,
                       REF_A64_O_RDONLY | REF_A64_O_DIRECTORY);
    if (dfd >= 0) {
        (void)ref_sc1(REF_A64_NR_CLOSE, dfd);
        root = r0;
    } else {
        dfd = ref_sc3(REF_A64_NR_OPENAT, REF_A64_AT_FDCWD, (long)d1,
                      REF_A64_O_RDONLY | REF_A64_O_DIRECTORY);
        if (dfd >= 0) {
            (void)ref_sc1(REF_A64_NR_CLOSE, dfd);
            root = r1;
        }
    }
    if (!root) return REF_ERR_IO;

    char path[128];
    ref_err_t perr = ref_format_slot_path(slot, root, path);
    if (perr != REF_ERR_OK) return perr;

    long fd = ref_sc3(REF_A64_NR_OPENAT, REF_A64_AT_FDCWD, (long)path, REF_A64_O_RDONLY);
    if (fd < 0) return REF_ERR_IO;

    ref_stream_init(ctx);
    ctx->slot = slot;
    uint8_t chunk[2048];
    ref_err_t err = REF_ERR_OK;
    for (;;) {
        long r = ref_sc3(REF_A64_NR_READ, fd, (long)chunk, (long)sizeof(chunk));
        if (r < 0) {
            err = REF_ERR_IO;
            break;
        }
        if (r == 0) break;
        err = ref_stream_feed(ctx, chunk, (uint32_t)r);
        if (err != REF_ERR_OK) break;
    }
    (void)ref_sc1(REF_A64_NR_CLOSE, fd);
    if (err != REF_ERR_OK) return err;
    return ref_stream_finish(ctx);
}
#endif

/* =========================================================================
 * 5. Porter-Duff UNDER Compositor & Pure-Integer Sobel Cyan Edge Detector
 * ========================================================================= */
static const uint8_t k_ref_bayer4x4[16] = {
     0u,  8u,  2u, 10u,
    12u,  4u, 14u,  6u,
     3u, 11u,  1u,  9u,
    15u,  7u, 13u,  5u
};

/* Minimal 5x7 uppercase + digit + separator font for subtle safe-zone badge */
static const uint8_t k_ref_font5x7[43][7] = {
    { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00 }, /*  0: ' ' */
    { 0x0E, 0x11, 0x13, 0x15, 0x19, 0x11, 0x0E }, /*  1: '0' */
    { 0x04, 0x0C, 0x04, 0x04, 0x04, 0x04, 0x0E }, /*  2: '1' */
    { 0x0E, 0x11, 0x01, 0x06, 0x08, 0x10, 0x1F }, /*  3: '2' */
    { 0x0E, 0x11, 0x01, 0x06, 0x01, 0x11, 0x0E }, /*  4: '3' */
    { 0x02, 0x06, 0x0A, 0x12, 0x1F, 0x02, 0x02 }, /*  5: '4' */
    { 0x1F, 0x10, 0x1E, 0x01, 0x01, 0x11, 0x0E }, /*  6: '5' */
    { 0x06, 0x08, 0x10, 0x1E, 0x11, 0x11, 0x0E }, /*  7: '6' */
    { 0x1F, 0x01, 0x02, 0x04, 0x08, 0x08, 0x08 }, /*  8: '7' */
    { 0x0E, 0x11, 0x11, 0x0E, 0x11, 0x11, 0x0E }, /*  9: '8' */
    { 0x0E, 0x11, 0x11, 0x0F, 0x01, 0x02, 0x0C }, /* 10: '9' */
    { 0x0E, 0x11, 0x11, 0x1F, 0x11, 0x11, 0x11 }, /* 11: 'A' */
    { 0x1E, 0x11, 0x11, 0x1E, 0x11, 0x11, 0x1E }, /* 12: 'B' */
    { 0x0E, 0x11, 0x10, 0x10, 0x10, 0x11, 0x0E }, /* 13: 'C' */
    { 0x1E, 0x11, 0x11, 0x11, 0x11, 0x11, 0x1E }, /* 14: 'D' */
    { 0x1F, 0x10, 0x10, 0x1E, 0x10, 0x10, 0x1F }, /* 15: 'E' */
    { 0x1F, 0x10, 0x10, 0x1E, 0x10, 0x10, 0x10 }, /* 16: 'F' */
    { 0x0E, 0x11, 0x10, 0x17, 0x11, 0x11, 0x0F }, /* 17: 'G' */
    { 0x11, 0x11, 0x11, 0x1F, 0x11, 0x11, 0x11 }, /* 18: 'H' */
    { 0x0E, 0x04, 0x04, 0x04, 0x04, 0x04, 0x0E }, /* 19: 'I' */
    { 0x07, 0x02, 0x02, 0x02, 0x12, 0x12, 0x0C }, /* 20: 'J' */
    { 0x11, 0x12, 0x14, 0x18, 0x14, 0x12, 0x11 }, /* 21: 'K' */
    { 0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x1F }, /* 22: 'L' */
    { 0x11, 0x1B, 0x15, 0x15, 0x11, 0x11, 0x11 }, /* 23: 'M' */
    { 0x11, 0x19, 0x15, 0x13, 0x11, 0x11, 0x11 }, /* 24: 'N' */
    { 0x0E, 0x11, 0x11, 0x11, 0x11, 0x11, 0x0E }, /* 25: 'O' */
    { 0x1E, 0x11, 0x11, 0x1E, 0x10, 0x10, 0x10 }, /* 26: 'P' */
    { 0x0E, 0x11, 0x11, 0x11, 0x15, 0x12, 0x0D }, /* 27: 'Q' */
    { 0x1E, 0x11, 0x11, 0x1E, 0x14, 0x12, 0x11 }, /* 28: 'R' */
    { 0x0E, 0x11, 0x10, 0x0E, 0x01, 0x11, 0x0E }, /* 29: 'S' */
    { 0x1F, 0x04, 0x04, 0x04, 0x04, 0x04, 0x04 }, /* 30: 'T' */
    { 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x0E }, /* 31: 'U' */
    { 0x11, 0x11, 0x11, 0x11, 0x11, 0x0A, 0x04 }, /* 32: 'V' */
    { 0x11, 0x11, 0x11, 0x15, 0x15, 0x1B, 0x11 }, /* 33: 'W' */
    { 0x11, 0x11, 0x0A, 0x04, 0x0A, 0x11, 0x11 }, /* 34: 'X' */
    { 0x11, 0x11, 0x0A, 0x04, 0x04, 0x04, 0x04 }, /* 35: 'Y' */
    { 0x1F, 0x01, 0x02, 0x04, 0x08, 0x10, 0x1F }, /* 36: 'Z' */
    { 0x00, 0x00, 0x06, 0x06, 0x00, 0x00, 0x00 }, /* 37: '*' middle dot */
    { 0x00, 0x00, 0x00, 0x1F, 0x00, 0x00, 0x00 }, /* 38: '-' */
    { 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x1F }, /* 39: '_' */
    { 0x19, 0x1A, 0x02, 0x04, 0x08, 0x0B, 0x13 }, /* 40: '%' */
    { 0x01, 0x02, 0x02, 0x04, 0x08, 0x08, 0x10 }, /* 41: '/' */
    { 0x00, 0x06, 0x06, 0x00, 0x06, 0x06, 0x00 }  /* 42: ':' */
};

static uint32_t ref_glyph_idx(char ch) {
    uint8_t c = (uint8_t)ch;
    if (c >= (uint8_t)'0' && c <= (uint8_t)'9') return 1u + (uint32_t)(c - (uint8_t)'0');
    if (c >= (uint8_t)'A' && c <= (uint8_t)'Z') return 11u + (uint32_t)(c - (uint8_t)'A');
    if (c >= (uint8_t)'a' && c <= (uint8_t)'z') return 11u + (uint32_t)(c - (uint8_t)'a');
    if (c == (uint8_t)'*') return 37u;
    if (c == (uint8_t)'-') return 38u;
    if (c == (uint8_t)'_') return 39u;
    if (c == (uint8_t)'%') return 40u;
    if (c == (uint8_t)'/') return 41u;
    if (c == (uint8_t)':') return 42u;
    return 0u;
}

uint16_t ref_under_rgba4444(uint16_t dst_hud, uint16_t src_px) {
    uint32_t sa = (uint32_t)(src_px & 0xFu);
    if (sa == 0u) return dst_hud;
    uint32_t da = (uint32_t)(dst_hud & 0xFu);
    if (da == 0u) return src_px;
    if (da == 15u) return dst_hud;

    uint32_t sr = (uint32_t)((src_px >> 12u) & 0xFu);
    uint32_t sg = (uint32_t)((src_px >>  8u) & 0xFu);
    uint32_t sb = (uint32_t)((src_px >>  4u) & 0xFu);
    uint32_t dr = (uint32_t)((dst_hud >> 12u) & 0xFu);
    uint32_t dg = (uint32_t)((dst_hud >>  8u) & 0xFu);
    uint32_t db = (uint32_t)((dst_hud >>  4u) & 0xFu);

    uint32_t inv_da = 15u - da;
    uint32_t w_dst  = da * 15u;
    uint32_t w_src  = sa * inv_da;
    uint32_t denom  = w_dst + w_src;
    if (denom == 0u) return 0u;
    uint32_t half = denom >> 1u;

    uint32_t or4 = (dr * w_dst + sr * w_src + half) / denom;
    uint32_t og4 = (dg * w_dst + sg * w_src + half) / denom;
    uint32_t ob4 = (db * w_dst + sb * w_src + half) / denom;
    uint32_t oa4 = (denom + 7u) / 15u;
    if (or4 > 15u) or4 = 15u;
    if (og4 > 15u) og4 = 15u;
    if (ob4 > 15u) ob4 = 15u;
    if (oa4 > 15u) oa4 = 15u;
    return (uint16_t)((or4 << 12u) | (og4 << 8u) | (ob4 << 4u) | oa4);
}

uint32_t ref_under_abgr8888(uint32_t dst_hud, uint16_t src_px) {
    uint32_t sa4 = (uint32_t)(src_px & 0xFu);
    if (sa4 == 0u) return dst_hud;
    uint32_t da = (dst_hud >> 24u) & 0xFFu;
    if (da == 255u) return dst_hud;

    uint32_t sr = ((uint32_t)((src_px >> 12u) & 0xFu)) * 17u;
    uint32_t sg = ((uint32_t)((src_px >>  8u) & 0xFu)) * 17u;
    uint32_t sb = ((uint32_t)((src_px >>  4u) & 0xFu)) * 17u;
    uint32_t sa = sa4 * 17u;
    if (da == 0u) return (sa << 24u) | (sb << 16u) | (sg << 8u) | sr;

    uint32_t dr = dst_hud & 0xFFu;
    uint32_t dg = (dst_hud >> 8u)  & 0xFFu;
    uint32_t db = (dst_hud >> 16u) & 0xFFu;
    uint32_t inv_da = 255u - da;
    uint32_t w_dst  = da * 255u;
    uint32_t w_src  = sa * inv_da;
    uint32_t denom  = w_dst + w_src;
    if (denom == 0u) return 0u;
    uint32_t half = denom >> 1u;

    uint32_t or8 = (dr * w_dst + sr * w_src + half) / denom;
    uint32_t og8 = (dg * w_dst + sg * w_src + half) / denom;
    uint32_t ob8 = (db * w_dst + sb * w_src + half) / denom;
    uint32_t oa8 = (denom + 127u) / 255u;
    if (or8 > 255u) or8 = 255u;
    if (og8 > 255u) og8 = 255u;
    if (ob8 > 255u) ob8 = 255u;
    if (oa8 > 255u) oa8 = 255u;
    return (oa8 << 24u) | (ob8 << 16u) | (og8 << 8u) | or8;
}

static void ref_put_px_safe(void *dst, uint32_t bw, uint32_t bh, uint32_t rowpx, uint32_t fmt,
                            uint32_t x, uint32_t y, uint16_t px16, ref_render_stats_t *st) {
    if ((px16 & 0xFu) == 0u || x >= bw || y >= bh) return;
    uint32_t top_lim = (bh >= 460u) ? REF_SAFE_Y_MIN : 24u;
    uint32_t bot_lim = (bh >= 460u) ? (REF_SAFE_Y_MAX + 1u) : (bh - 24u);
    if (y < top_lim || y >= bot_lim) return; /* HARD INVARIANT: 0 px on Sony bars! */

    if (fmt == 1u) {
        uint16_t *p = (uint16_t *)dst + y * rowpx + x;
        *p = ref_under_rgba4444(*p, px16);
    } else if (fmt == 2u) {
        uint32_t *p = (uint32_t *)dst + y * rowpx + x;
        *p = ref_under_abgr8888(*p, px16);
    }
    if (st) {
        st->drawn_px++;
        if (y < REF_SAFE_Y_MIN) st->top_bar_px++;
        if (y > REF_SAFE_Y_MAX) st->bot_bar_px++;
    }
}

/* Sample 8-bit luma [0..255] from any loaded '.CLGR' format at native coords (sx, sy) */
static uint32_t ref_sample_luma8(const ref_storyboard_ctx_t *ctx, uint32_t sx, uint32_t sy) {
    uint32_t w = ctx->hdr.width;
    uint32_t h = ctx->hdr.height;
    if (sx >= w) sx = w - 1u;
    if (sy >= h) sy = h - 1u;
    uint32_t idx = sy * w + sx;

    if (ctx->hdr.format == (uint16_t)REF_FMT_RGBA4444_320x180) {
        uint16_t px = ref_rd16(ctx->payload + idx * 2u);
        uint32_t r = ((px >> 12u) & 0xFu) * 17u;
        uint32_t g = ((px >>  8u) & 0xFu) * 17u;
        uint32_t b = ((px >>  4u) & 0xFu) * 17u;
        return (54u * r + 183u * g + 19u * b + 128u) >> 8u; /* BT.709 integer luma */
    }
    if (ctx->hdr.format == (uint16_t)REF_FMT_LUMA8_320x180) {
        return (uint32_t)ctx->payload[idx];
    }
    /* Packed 4-bit nibble formats (EDGE4 or LUMA4): low nibble = even x, high nibble = odd x */
    uint8_t byte = ctx->payload[idx >> 1u];
    uint32_t nib = ((idx & 1u) == 0u) ? (uint32_t)(byte & 0x0Fu) : (uint32_t)((byte >> 4u) & 0x0Fu);
    return nib * 17u;
}

/* Sample RGB444 (12-bit, alpha=0) from any loaded '.CLGR' format at native coords (sx, sy) */
static uint16_t ref_sample_rgb444(const ref_storyboard_ctx_t *ctx, uint32_t sx, uint32_t sy) {
    uint32_t w = ctx->hdr.width;
    uint32_t h = ctx->hdr.height;
    if (sx >= w) sx = w - 1u;
    if (sy >= h) sy = h - 1u;
    uint32_t idx = sy * w + sx;

    if (ctx->hdr.format == (uint16_t)REF_FMT_RGBA4444_320x180) {
        return (uint16_t)(ref_rd16(ctx->payload + idx * 2u) & 0xFFF0u);
    }
    uint32_t l4 = ref_sample_luma8(ctx, sx, sy) >> 4u;
    if (ctx->hdr.format == (uint16_t)REF_FMT_EDGE4_640x360) {
        /* Tint edge-only payloads crisp cyan even in onion/split mode */
        return (uint16_t)(((l4 >> 2u) << 12u) | (l4 << 8u) | (l4 << 4u));
    }
    return (uint16_t)((l4 << 12u) | (l4 << 8u) | (l4 << 4u));
}

/* Pure-integer 3x3 Sobel gradient magnitude |Gx| + |Gy| (returns 0..1020) */
static uint32_t ref_sobel_mag_at(const ref_storyboard_ctx_t *ctx, uint32_t sx, uint32_t sy) {
    uint32_t w = ctx->hdr.width;
    uint32_t h = ctx->hdr.height;
    if (sx == 0u || sy == 0u || sx + 1u >= w || sy + 1u >= h) return 0u;

    int32_t p00 = (int32_t)ref_sample_luma8(ctx, sx - 1u, sy - 1u);
    int32_t p01 = (int32_t)ref_sample_luma8(ctx, sx,      sy - 1u);
    int32_t p02 = (int32_t)ref_sample_luma8(ctx, sx + 1u, sy - 1u);
    int32_t p10 = (int32_t)ref_sample_luma8(ctx, sx - 1u, sy);
    int32_t p12 = (int32_t)ref_sample_luma8(ctx, sx + 1u, sy);
    int32_t p20 = (int32_t)ref_sample_luma8(ctx, sx - 1u, sy + 1u);
    int32_t p21 = (int32_t)ref_sample_luma8(ctx, sx,      sy + 1u);
    int32_t p22 = (int32_t)ref_sample_luma8(ctx, sx + 1u, sy + 1u);

    int32_t gx = -p00 + p02 - (p10 << 1) + (p12 << 1) - p20 + p22;
    int32_t gy = -p00 - (p01 << 1) - p02 + p20 + (p21 << 1) + p22;
    if (gx < 0) gx = -gx;
    if (gy < 0) gy = -gy;
    return (uint32_t)(gx + gy);
}

static void ref_draw_badge_pill(void *dst, uint32_t bw, uint32_t bh, uint32_t rowpx, uint32_t fmt,
                                const ref_storyboard_ctx_t *ctx, ref_render_mode_t mode,
                                ref_render_stats_t *st) {
    char txt[48];
    uint32_t p = 0u;
    txt[0] = '\0';

    static const char pfx[] = "REF 0";
    for (uint32_t i = 0u; pfx[i]; ++i) txt[p++] = pfx[i];
    txt[p++] = (char)('0' + ((ctx->slot >= 1u && ctx->slot <= 4u) ? ctx->slot : 1u));
    txt[p++] = ' '; txt[p++] = '*'; txt[p++] = ' ';

    const char *mlbl = "SOBEL CYAN";
    if (mode == REF_MODE_ONION_25)      mlbl = "ONION 25%";
    else if (mode == REF_MODE_ONION_40) mlbl = "ONION 40%";
    else if (mode == REF_MODE_SPLIT_WIPE_50) mlbl = "SPLIT 50/50";
    for (uint32_t i = 0u; mlbl[i] && p < 34u; ++i) txt[p++] = mlbl[i];

    if (ctx->hdr.title[0] != '\0' && p + 4u < 47u) {
        txt[p++] = ' '; txt[p++] = '*'; txt[p++] = ' ';
        for (uint32_t i = 0u; i < 7u && ctx->hdr.title[i] != '\0' && p < 47u; ++i) {
            txt[p++] = ctx->hdr.title[i];
        }
    }
    txt[p] = '\0';

    uint32_t ng = p;
    uint32_t text_w = ng * 6u - 1u;
    uint32_t pad_x = 10u;
    uint32_t pill_w = text_w + 2u * pad_x;
    uint32_t pill_h = 20u;
    uint32_t px0 = 16u; /* Lower-left safe corner inside active 16:9 frame */
    uint32_t py0 = (bh >= 460u) ? 394u : (bh - 44u); /* y = 394..413 strictly < 432 */
    uint32_t gx0 = px0 + pad_x;
    uint32_t gy0 = py0 + (pill_h - 7u) / 2u;

    uint16_t accent16 = (mode == REF_MODE_SOBEL_CYAN) ? 0x2EFFu : 0xFA2Fu;
    uint16_t glass16  = 0x111Cu;
    uint16_t text16   = 0xFFFFu;

    for (uint32_t dy = 0u; dy < pill_h; ++dy) {
        uint32_t y = py0 + dy;
        for (uint32_t dx = 0u; dx < pill_w; ++dx) {
            if ((dy == 0u || dy == pill_h - 1u) && (dx == 0u || dx == pill_w - 1u)) continue;
            uint32_t x = px0 + dx;
            int is_border = (dy == 0u || dy == pill_h - 1u || dx == 0u || dx == pill_w - 1u);
            uint16_t col = is_border ? accent16 : glass16;
            if (!is_border && dx <= 3u) {
                col = accent16;
            } else if (!is_border && y >= gy0 && y < gy0 + 7u && x >= gx0) {
                uint32_t rx = x - gx0;
                uint32_t gi = rx / 6u;
                uint32_t gc = rx % 6u;
                if (gi < ng && gc < 5u) {
                    uint32_t idx = ref_glyph_idx(txt[gi]);
                    if ((k_ref_font5x7[idx][y - gy0] & (0x10u >> gc)) != 0u) col = text16;
                }
            }
            ref_put_px_safe(dst, bw, bh, rowpx, fmt, x, y, col, st);
        }
    }
}

void ref_storyboard_render_offbmp(
    void *dst_virt, uint32_t bmp_w, uint32_t bmp_h, uint32_t rowpx, uint32_t fmt,
    const ref_storyboard_ctx_t *ctx, ref_render_mode_t mode,
    uint32_t edge_thresh, uint32_t show_badge,
    ref_render_stats_t *out_stats)
{
    if (out_stats) {
        out_stats->drawn_px   = 0u;
        out_stats->edge_px    = 0u;
        out_stats->top_bar_px = 0u;
        out_stats->bot_bar_px = 0u;
    }
    if (!dst_virt || !ctx || !ctx->loaded || mode == REF_MODE_OFF ||
        bmp_w < 320u || bmp_h < 240u || rowpx < bmp_w) {
        return;
    }

    /* Active 16:9 letterbox band strictly inside Sony safe zone y = 48..431 */
    uint32_t y0 = (bmp_h == REF_OSD_H) ? REF_ACTIVE_Y0 : ((bmp_h - (bmp_w * 9u) / 16u) / 2u);
    uint32_t ah = (bmp_h == REF_OSD_H) ? REF_ACTIVE_H  : ((bmp_w * 9u) / 16u);
    if (y0 < REF_SAFE_Y_MIN && bmp_h >= 460u) y0 = REF_SAFE_Y_MIN;
    if (bmp_h >= 460u && y0 + ah > REF_SAFE_Y_MAX + 1u) ah = (REF_SAFE_Y_MAX + 1u) - y0;

    /* Draw badge pill FIRST via Porter-Duff UNDER Sony HUD so both real Sony HUD
     * AND the badge text stay razor-sharp above the storyboard edge/onion layer! */
    if (show_badge) {
        ref_draw_badge_pill(dst_virt, bmp_w, bmp_h, rowpx, fmt, ctx, mode, out_stats);
    }

    uint32_t sw = ctx->hdr.width;
    uint32_t sh = ctx->hdr.height;

    if (mode == REF_MODE_ONION_25 || mode == REF_MODE_ONION_40) {
        /* 25% -> 3.75/15 (Bayer dithered 3/4); 40% -> exact 6/15 */
        for (uint32_t vy = 0u; vy < ah; ++vy) {
            uint32_t dy = y0 + vy;
            uint32_t sy = (vy * sh) / ah;
            uint32_t by4 = (vy & 3u) << 2u;
            for (uint32_t dx = 0u; dx < bmp_w; ++dx) {
                uint32_t sx = (dx * sw) / bmp_w;
                uint16_t rgb = ref_sample_rgb444(ctx, sx, sy);
                uint32_t a4;
                if (mode == REF_MODE_ONION_40) {
                    a4 = 6u;
                } else {
                    uint32_t b = k_ref_bayer4x4[by4 | (dx & 3u)];
                    a4 = (b < 12u) ? 4u : 3u; /* Mean = (12*4 + 4*3)/16 = 3.75/15 = 25.0%! */
                }
                ref_put_px_safe(dst_virt, bmp_w, bmp_h, rowpx, fmt, dx, dy,
                                (uint16_t)(rgb | a4), out_stats);
            }
        }
    } else if (mode == REF_MODE_SPLIT_WIPE_50) {
        uint32_t mid = bmp_w / 2u;
        for (uint32_t vy = 0u; vy < ah; ++vy) {
            uint32_t dy = y0 + vy;
            uint32_t sy = (vy * sh) / ah;
            for (uint32_t dx = 0u; dx + 1u < mid; ++dx) {
                uint32_t sx = (dx * sw) / bmp_w;
                uint16_t rgb = ref_sample_rgb444(ctx, sx, sy);
                ref_put_px_safe(dst_virt, bmp_w, bmp_h, rowpx, fmt, dx, dy,
                                (uint16_t)(rgb | 0xFu), out_stats);
            }
            /* Crisp 2 px warm gold center divider hairline */
            if (mid >= 1u) {
                ref_put_px_safe(dst_virt, bmp_w, bmp_h, rowpx, fmt, mid - 1u, dy,
                                REF_DIVIDER_RGBA4444, out_stats);
                ref_put_px_safe(dst_virt, bmp_w, bmp_h, rowpx, fmt, mid, dy,
                                REF_DIVIDER_RGBA4444, out_stats);
            }
        }
    } else if (mode == REF_MODE_SOBEL_CYAN) {
        if (ctx->hdr.format == (uint16_t)REF_FMT_EDGE4_640x360) {
            uint32_t thr = (edge_thresh > 0u) ? edge_thresh : 4u;
            for (uint32_t vy = 0u; vy < ah; ++vy) {
                uint32_t dy = y0 + vy;
                uint32_t sy = (vy * sh) / ah;
                for (uint32_t dx = 0u; dx < bmp_w; ++dx) {
                    uint32_t sx = (dx * sw) / bmp_w;
                    uint32_t idx = sy * sw + sx;
                    uint8_t byte = ctx->payload[idx >> 1u];
                    uint32_t e4 = ((idx & 1u) == 0u) ? (uint32_t)(byte & 0x0Fu) : (uint32_t)((byte >> 4u) & 0x0Fu);
                    if (e4 >= thr) {
                        uint16_t col = (e4 >= 10u) ? 0x2EFFu : ((e4 >= 7u) ? 0x1DDDu : 0x19ABu);
                        ref_put_px_safe(dst_virt, bmp_w, bmp_h, rowpx, fmt, dx, dy, col, out_stats);
                        if (out_stats) out_stats->edge_px++;
                    }
                }
            }
        } else {
            /* Real-time pure-integer 3x3 Sobel with crisp hairline thinning */
            uint32_t thr = (edge_thresh > 0u) ? edge_thresh : 96u;
            for (uint32_t vy = 0u; vy < ah; ++vy) {
                uint32_t dy = y0 + vy;
                uint32_t sy = (vy * sh) / ah;
                /* For 320x180 -> 640x360 (2x upscale), draw on primary even sub-row/col for hairline crispness */
                int is_2x = (sw * 2u == bmp_w && sh * 2u == ah);
                for (uint32_t dx = 0u; dx < bmp_w; ++dx) {
                    if (is_2x && ((dx & 1u) != 0u || (vy & 1u) != 0u)) continue;
                    uint32_t sx = (dx * sw) / bmp_w;
                    uint32_t mag = ref_sobel_mag_at(ctx, sx, sy);
                    if (mag >= thr) {
                        uint16_t col = (mag >= thr * 2u) ? 0x2EFFu : 0x1CCDu;
                        ref_put_px_safe(dst_virt, bmp_w, bmp_h, rowpx, fmt, dx, dy, col, out_stats);
                        if (out_stats) out_stats->edge_px++;
                    }
                }
            }
        }
    }
}
