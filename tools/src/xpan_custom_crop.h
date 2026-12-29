/*
 * xpan_custom_crop.h — Wave 35 Full Custom Crop Parity (Aspect6 + Creator Ratios)
 *                      + Non-Destructive Adobe `crs:` XMP Sidecar + EXIF Film-Roll Tag
 *                      + Strict 0-NAND Ver. 2.01 `libInfraFsys.so` Helpers
 *
 * Exclusively owned by `xpan_stills_c2_v1`.
 * Freestanding pure-integer C (0 FP, 0 libc, 0 R_AARCH64_ABS64 / pointer tables).
 */
#ifndef XPAN_CUSTOM_CROP_H
#define XPAN_CUSTOM_CROP_H

enum xpan_crop_ratio {
    XPAN_CROP_OFF   = 0u, /* 3:2 Full Frame (7008x4672), Stock */
    XPAN_CROP_65_24 = 1u, /* 65:24 XPAN (7008x2592) — CP HW MCU16 + XMP */
    XPAN_CROP_235_1 = 2u, /* 2.35:1 Scope (7008x2976) — CP HW MCU16 + XMP */
    XPAN_CROP_240_1 = 3u, /* 2.40:1 DCI Scope (7008x2928) — Live Mask + XMP */
    XPAN_CROP_16_9  = 4u, /* 16:9 Widescreen (7008x3936) — Live Mask + XMP */
    XPAN_CROP_1_1   = 5u, /* 1:1 Square (4672x4672) — Live Pillarbox + XMP */
    XPAN_CROP_4_5   = 6u, /* 4:5 Instagram Portrait (3744x4672) — Live Pillarbox + XMP */
    XPAN_CROP_9_16  = 7u, /* 9:16 Vertical (2624x4672) — Live Pillarbox + XMP */
    XPAN_CROP_5_4   = 8u, /* 5:4 Large Format (5840x4672) — Live Pillarbox + XMP */
    XPAN_CROP_7_6   = 9u, /* 7:6 Medium Format (5456x4672) — Live Pillarbox + XMP */
    XPAN_CROP_COUNT = 10u
};

/* Compact inline-string spec table (26 B/entry, ZERO const char* pointers -> ZERO R_AARCH64_ABS64!) */
struct xpan_crop_spec {
    u16 crop_num;
    u16 crop_den;
    u16 ff_w;
    u16 ff_h;
    u8  cp_mode;     /* 0=Off(clean 3:2), 1=65:24 CP HW, 2=2.35:1 CP HW */
    u8  is_vertical; /* 0=letterbox (wider than 3:2), 1=pillarbox (narrower than 3:2) */
    char name[11];   /* Aspect label for XMP/EXIF/toast */
    char pill[5];    /* Compact Zone A micro-status pill tag */
};

static const struct xpan_crop_spec XPAN_CROP_SPECS[XPAN_CROP_COUNT] = {
    {  3u,  2u, 7008u, 4672u, 0u, 0u, "3:2 FULL",   ""     },
    { 65u, 24u, 7008u, 2592u, 1u, 0u, "65:24 XPAN", "XPAN" },
    { 47u, 20u, 7008u, 2976u, 2u, 0u, "2.35:1",     "2.35" },
    { 12u,  5u, 7008u, 2928u, 0u, 0u, "2.40:1",     "2.40" },
    { 16u,  9u, 7008u, 3936u, 0u, 0u, "16:9",       "16:9" },
    {  1u,  1u, 4672u, 4672u, 0u, 1u, "1:1",        "1:1"  },
    {  4u,  5u, 3744u, 4672u, 0u, 1u, "4:5",        "4:5"  },
    {  9u, 16u, 2624u, 4672u, 0u, 1u, "9:16",       "9:16" },
    {  5u,  4u, 5840u, 4672u, 0u, 1u, "5:4",        "5:4"  },
    {  7u,  6u, 5456u, 4672u, 0u, 1u, "7:6",        "7:6"  },
};

static inline const struct xpan_crop_spec *xpan_crop_spec_at(u32 idx) {
    return (idx < XPAN_CROP_COUNT) ? &XPAN_CROP_SPECS[idx] : &XPAN_CROP_SPECS[0];
}

__attribute__((noinline))
static u32 xpan_xmp_put(char *dst, u32 pos, u32 cap, const char *s, int sanitize) {
    if (!s) return pos;
    while (*s && pos + 1u < cap) {
        char c = *s++;
        if (sanitize && (c == '<' || c == '>' || c == '&' || c == '"' || c == '\'')) c = ' ';
        dst[pos++] = c;
    }
    return pos;
}

__attribute__((noinline))
static u32 xpan_xmp_put_u32(char *dst, u32 pos, u32 cap, u32 v) {
    char t[10];
    u32 n = 0u;
    if (v == 0u) { if (pos + 1u < cap) dst[pos++] = '0'; return pos; }
    while (v > 0u && n < 10u) { t[n++] = (char)('0' + (v % 10u)); v /= 10u; }
    while (n > 0u && pos + 1u < cap) dst[pos++] = t[--n];
    return pos;
}

__attribute__((noinline))
static u32 xpan_xmp_put_ppm(char *dst, u32 pos, u32 cap, u32 ppm) {
    if (ppm >= 1000000u) return xpan_xmp_put(dst, pos, cap, "1.000000", 0);
    if (pos + 9u >= cap) return pos;
    dst[pos++] = '0';
    dst[pos++] = '.';
    u32 div = 100000u;
    for (u32 i = 0u; i < 6u; i++) {
        dst[pos++] = (char)('0' + ((ppm / div) % 10u));
        div /= 10u;
    }
    return pos;
}

/* Format confirmation toast dynamically (preserves Wave 10-33 strings verbatim for modes 0/1/2!) */
__attribute__((noinline))
static void xpan_format_crop_toast(char out[36], u32 crop_idx) {
    const struct xpan_crop_spec *sp = xpan_crop_spec_at(crop_idx);
    u32 p = 0u;
    if (crop_idx == XPAN_CROP_OFF) {
        p = xpan_xmp_put(out, p, 36u, "PANO: OFF * 3:2 FULL", 0);
    } else {
        p = xpan_xmp_put(out, p, 36u, (crop_idx <= XPAN_CROP_235_1) ? "PANO: " : "CROP: ", 0);
        p = xpan_xmp_put(out, p, 36u, sp->name, 0);
        p = xpan_xmp_put(out, p, 36u, " * ", 0);
        p = xpan_xmp_put_u32(out, p, 36u, sp->ff_w);
        p = xpan_xmp_put(out, p, 36u, "x", 0);
        p = xpan_xmp_put_u32(out, p, 36u, sp->ff_h);
        if (crop_idx > XPAN_CROP_235_1) p = xpan_xmp_put(out, p, 36u, " +XMP", 0);
    }
    out[p] = '\0';
}

__attribute__((noinline))
static void xpan_calc_crop_bars(u32 bmp_w, u32 bmp_h, u32 disp_num, u32 disp_den,
                                u32 crop_idx, u32 *out_bar_h, u32 *out_bar_w) {
    if (out_bar_h) *out_bar_h = 0u;
    if (out_bar_w) *out_bar_w = 0u;
    if (crop_idx == 0u || crop_idx >= XPAN_CROP_COUNT ||
        bmp_w < 160u || bmp_h < 120u || disp_num == 0u || disp_den == 0u) {
        return;
    }
    const struct xpan_crop_spec *sp = &XPAN_CROP_SPECS[crop_idx];
    if (sp->is_vertical == 0u) {
        u32 den = disp_den * (u32)sp->crop_num;
        if (den == 0u) return;
        u32 active_h = (bmp_h * disp_num * (u32)sp->crop_den + (den >> 1u)) / den;
        active_h &= ~1u;
        if (active_h < bmp_h && (bmp_h - active_h) >= 4u && out_bar_h) {
            *out_bar_h = (bmp_h - active_h) >> 1u;
        }
    } else {
        u32 den = 3u * (u32)sp->crop_den;
        if (den == 0u) return;
        u32 active_w = (bmp_w * 2u * (u32)sp->crop_num + (den >> 1u)) / den;
        active_w &= ~1u;
        if (active_w < bmp_w && (bmp_w - active_w) >= 4u && out_bar_w) {
            *out_bar_w = (bmp_w - active_w) >> 1u;
        }
    }
}

__attribute__((noinline))
static int xpan_calc_crop_xmp_rect_ppm(u32 crop_idx,
                                       u32 *out_top_ppm, u32 *out_left_ppm,
                                       u32 *out_bot_ppm, u32 *out_right_ppm) {
    if (crop_idx == 0u || crop_idx >= XPAN_CROP_COUNT) {
        if (out_top_ppm)   *out_top_ppm   = 0u;
        if (out_left_ppm)  *out_left_ppm  = 0u;
        if (out_bot_ppm)   *out_bot_ppm   = 1000000u;
        if (out_right_ppm) *out_right_ppm = 1000000u;
        return 0;
    }
    const struct xpan_crop_spec *sp = &XPAN_CROP_SPECS[crop_idx];
    u32 cn = (u32)sp->crop_num, cd = (u32)sp->crop_den;
    u32 top = 0u, left = 0u, bot = 1000000u, right = 1000000u;
    if (2u * cn > 3u * cd) {
        u32 den = 2u * cn;
        u32 h_ppm = (u32)((3ULL * (u64)cd * 1000000ULL + (u64)(den >> 1u)) / (u64)den);
        if (h_ppm > 1000000u) h_ppm = 1000000u;
        top = (1000000u - h_ppm) >> 1u;
        bot = 1000000u - top;
    } else if (2u * cn < 3u * cd) {
        u32 den = 3u * cd;
        u32 w_ppm = (u32)((2ULL * (u64)cn * 1000000ULL + (u64)(den >> 1u)) / (u64)den);
        if (w_ppm > 1000000u) w_ppm = 1000000u;
        left  = (1000000u - w_ppm) >> 1u;
        right = 1000000u - left;
    }
    if (out_top_ppm)   *out_top_ppm   = top;
    if (out_left_ppm)  *out_left_ppm  = left;
    if (out_bot_ppm)   *out_bot_ppm   = bot;
    if (out_right_ppm) *out_right_ppm = right;
    return 1;
}

#ifdef HOST_TEST
__attribute__((noinline))
static u32 xpan_format_xmp_sidecar(char *out, u32 cap, u32 crop_idx, const char *film_roll_tag) {
    if (!out || cap < 768u || crop_idx == 0u || crop_idx >= XPAN_CROP_COUNT) return 0u;
    u32 rect[4] = { 0u, 0u, 1000000u, 1000000u };
    if (!xpan_calc_crop_xmp_rect_ppm(crop_idx, &rect[0], &rect[1], &rect[2], &rect[3])) return 0u;
    const struct xpan_crop_spec *sp = &XPAN_CROP_SPECS[crop_idx];
    const char *roll = (film_roll_tag && film_roll_tag[0] != '\0') ? film_roll_tag : "SONY STOCK";

    static const char k_attrs[] =
        "\" crs:CropLeft=\"\0"
        "\" crs:CropBottom=\"\0"
        "\" crs:CropRight=\"\0";

    char meta[56];
    u32 mp = xpan_xmp_put(meta, 0u, sizeof(meta), "Crop=", 0);
    mp = xpan_xmp_put(meta, mp, sizeof(meta), sp->name, 1);
    mp = xpan_xmp_put(meta, mp, sizeof(meta), "; FilmRoll=", 0);
    mp = xpan_xmp_put(meta, mp, sizeof(meta), roll, 1);
    meta[mp] = '\0';

    u32 p = xpan_xmp_put(out, 0u, cap,
        "<x:xmpmeta xmlns:x=\"adobe:ns:meta/\"><rdf:RDF xmlns:rdf=\"http://www.w3.org/1999/02/22-rdf-syntax-ns#\">"
        "<rdf:Description rdf:about=\"\" xmlns:crs=\"http://ns.adobe.com/camera-raw-settings/1.0/\" "
        "xmlns:exif=\"http://ns.adobe.com/exif/1.0/\" xmlns:tiff=\"http://ns.adobe.com/tiff/1.0/\" "
        "crs:Version=\"15.0\" crs:HasSettings=\"True\" crs:HasCrop=\"True\" crs:CropTop=\"", 0);
    const char *ak = k_attrs;
    for (u32 i = 0u; i < 4u; i++) {
        p = xpan_xmp_put_ppm(out, p, cap, rect[i]);
        if (i < 3u) {
            p = xpan_xmp_put(out, p, cap, ak, 0);
            while (*ak) ak++;
            ak++;
        }
    }
    p = xpan_xmp_put(out, p, cap, "\" crs:CropAngle=\"0\" crs:CropConstrainToWarp=\"0\" tiff:ImageDescription=\"", 0);
    p = xpan_xmp_put(out, p, cap, meta, 0);
    p = xpan_xmp_put(out, p, cap, "\" exif:UserComment=\"", 0);
    p = xpan_xmp_put(out, p, cap, meta, 0);
    p = xpan_xmp_put(out, p, cap, "\"/></rdf:RDF></x:xmpmeta>\n", 0);
    out[p] = '\0';
    return p;
}

__attribute__((noinline))
static inline char xpan_fsys_validate_drive(int mmca_ret, int mmcb_ret, u32 mount_mask) {
    int cands[2] = { mmca_ret, mmcb_ret };
    for (u32 i = 0u; i < 2u; i++) {
        int ch = cands[i];
        if (ch >= 'a' && ch <= 'z') ch -= ('a' - 'A');
        if (ch >= 'A' && ch <= 'Z' && ((mount_mask >> (u32)(ch - 'A')) & 1u) != 0u) return (char)ch;
    }
    return 0;
}
#endif /* HOST_TEST */

__attribute__((noinline))
static const char *xpan_fsys_basename_only(const char *path) {
    if (!path || !path[0]) return 0;
    const char *base = path;
    for (const char *p = path; *p; p++) if (*p == '/' || *p == '\\') base = p + 1;
    if (!base[0]) return 0;
    for (const char *p = base; *p; p++) if (*p == '/' || *p == '\\' || *p == ':') return 0;
    return base;
}

__attribute__((noinline))
static int xpan_arw_to_xmp_path(const char *arw_path, char *xmp_out, u32 cap) {
    if (!arw_path || !xmp_out || cap < 8u) return 0;
    u32 n = 0u;
    while (arw_path[n]) n++;
    if (n < 5u || n + 1u > cap || arw_path[n - 4u] != '.') return 0;
    u32 c1 = (u8)arw_path[n - 3u] & ~0x20u;
    u32 c2 = (u8)arw_path[n - 2u] & ~0x20u;
    u32 c3 = (u8)arw_path[n - 1u] & ~0x20u;
    if (c1 != 'A' || c2 != 'R' || c3 != 'W') return 0;
    for (u32 i = 0u; i < n - 3u; i++) xmp_out[i] = arw_path[i];
    xmp_out[n - 3u] = 'x'; xmp_out[n - 2u] = 'm'; xmp_out[n - 1u] = 'p'; xmp_out[n] = '\0';
    return 1;
}

#endif /* XPAN_CUSTOM_CROP_H */
