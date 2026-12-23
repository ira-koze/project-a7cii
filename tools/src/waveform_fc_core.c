/*
 * waveform_fc_core.c — Pure freestanding C UYVY Waveform Monitor, Chroma Vectorscope,
 *                      Luma Histogram, ARRI/CineAlta Exposure-Key & Spectrum False Color,
 *                      On-Screen IRE Reference Scale Bar, & HUD-Underlay Compositor
 * Target: Sony ILCE-7CM2 (a7C II, Ver. 2.01) ARM64 (0 B .data, 0 B .bss, zero libc).
 */
#include "waveform_fc_core.h"
#ifdef __ARM_NEON
#include <arm_neon.h>
#endif

static u16 rd_u16(const u8 *p) {
    return (u16)((u16)p[0] | ((u16)p[1] << 8));
}

static u32 rd_u32(const u8 *p) {
    return (u32)p[0] | ((u32)p[1] << 8) | ((u32)p[2] << 16) | ((u32)p[3] << 24);
}

static u64 rd_u64(const u8 *p) {
    return (u64)rd_u32(p) | ((u64)rd_u32(p + 4) << 32);
}

static u32 clamp_u8_i(int v) {
    if (v < 0) return 0u;
    if (v > 255) return 255u;
    return (u32)v;
}

static int abs_i(int v) {
    return (v < 0) ? -v : v;
}

/* Pack (r, g, b, a) into either ARGB8888 (0xAARRGGBB) or libObj native ABGR8888 (0xAABBGGRR). */
static u32 pack_rgba(u32 r, u32 g, u32 b, u32 a, wf_pixfmt_t fmt) {
    if (fmt == WF_PIXFMT_ABGR8888) {
        return (a << 24) | (b << 16) | (g << 8) | r;
    }
    return (a << 24) | (r << 16) | (g << 8) | b;
}

/* Pack ABGR8888 (0xAABBGGRR) into Ver. 2.01 libObj BMP_PixelFormat==1 16-bit RGBA4444
   (libra::FormatInfo[7] @ libObj+0x27fab8: R:4@[15:12], G:4@[11:8], B:4@[7:4], A:4@[3:0]). */
u16 wf_pack_rgba4444_from_abgr8888(u32 abgr) {
    u32 r4 = (abgr >> 4u)  & 0x000Fu;
    u32 g4 = (abgr >> 12u) & 0x000Fu;
    u32 b4 = (abgr >> 20u) & 0x000Fu;
    u32 a4 = (abgr >> 28u) & 0x000Fu;
    return (u16)((r4 << 12u) | (g4 << 8u) | (b4 << 4u) | a4);
}

/* Bulk-pack ABGR8888 pixel array into native 16-bit RGBA4444 (supports in-place dst16 == (u16 *)src32). */
void wf_pack_buffer_abgr8888_to_rgba4444(u16 *dst16, const u32 *src32, u32 count) {
    if (!dst16 || !src32 || count == 0u) return;
    u32 i = 0u;
#ifdef __ARM_NEON
    const uint8x16_t mask_hi = vdupq_n_u8(0xF0u);
    for (; i + 16u <= count; i += 16u) {
        uint8x16x4_t p = vld4q_u8((const u8 *)(src32 + i));
        /* LE u16 = ((R & 0xF0) | (G >> 4)) << 8 | ((B & 0xF0) | (A >> 4)) */
        uint8x16_t lo = vorrq_u8(vandq_u8(p.val[2], mask_hi), vshrq_n_u8(p.val[3], 4));
        uint8x16_t hi = vorrq_u8(vandq_u8(p.val[0], mask_hi), vshrq_n_u8(p.val[1], 4));
        uint8x16x2_t packed;
        packed.val[0] = lo;
        packed.val[1] = hi;
        vst2q_u8((u8 *)(dst16 + i), packed);
    }
#endif
    for (; i < count; i++) {
        dst16[i] = wf_pack_rgba4444_from_abgr8888(src32[i]);
    }
}

/* Straight-alpha Porter-Duff `dst_hud OVER src_scope` for 16-bit RGBA4444 OffBitmap surfaces.
   Guarantees:
     1. Transparent scope pixels (src_a == 0) leave OffBitmap 100% untouched.
     2. Freshly-cleared transparent video pixels (dst_a == 0) receive pure src_scope (0 self-blending!).
     3. Opaque Sony HUD pixels (dst_a == 0xF) remain 100% razor-sharp on top of False Color & Scopes.
     4. Anti-aliased Sony HUD glyph edges (0 < dst_a < 0xF) composite smoothly over src_scope. */
u16 wf_composite_under_hud_rgba4444(u16 dst_hud, u16 src_scope) {
    u32 sa = (u32)(src_scope & 0x000Fu);
    if (sa == 0u) return dst_hud;
    u32 da = (u32)(dst_hud & 0x000Fu);
    if (da == 0u) return src_scope;
    if (da == 0x000Fu) return dst_hud;

    u32 inv_da = 15u - da;
    u32 w_dst  = da * 15u;
    u32 w_src  = sa * inv_da;
    u32 oa_225 = w_dst + w_src; /* >= 29 since da >= 1 and sa >= 1 */

    u32 dr = (dst_hud >> 12u) & 0x000Fu;
    u32 dg = (dst_hud >>  8u) & 0x000Fu;
    u32 db = (dst_hud >>  4u) & 0x000Fu;
    u32 sr = (src_scope >> 12u) & 0x000Fu;
    u32 sg = (src_scope >>  8u) & 0x000Fu;
    u32 sb = (src_scope >>  4u) & 0x000Fu;

    u32 half = oa_225 >> 1u;
    u32 or4  = (dr * w_dst + sr * w_src + half) / oa_225;
    u32 og4  = (dg * w_dst + sg * w_src + half) / oa_225;
    u32 ob4  = (db * w_dst + sb * w_src + half) / oa_225;
    u32 oa4  = (oa_225 + 7u) / 15u;
    if (or4 > 15u) or4 = 15u;
    if (og4 > 15u) og4 = 15u;
    if (ob4 > 15u) ob4 = 15u;
    if (oa4 > 15u) oa4 = 15u;
    return (u16)((or4 << 12u) | (og4 << 8u) | (ob4 << 4u) | oa4);
}

/* Straight-alpha Porter-Duff `dst_hud OVER src_scope` for 32-bit ABGR8888 OffBitmap surfaces. */
u32 wf_composite_under_hud_abgr8888(u32 dst_hud, u32 src_scope) {
    u32 sa = (src_scope >> 24u) & 0xFFu;
    if (sa == 0u) return dst_hud;
    u32 da = (dst_hud >> 24u) & 0xFFu;
    if (da == 0u) return src_scope;
    if (da == 0xFFu) return dst_hud;

    u32 inv_da = 255u - da;
    u32 w_dst  = da * 255u;
    u32 w_src  = sa * inv_da;
    u32 oa_den = w_dst + w_src;

    u32 dr = dst_hud & 0xFFu;
    u32 dg = (dst_hud >> 8u)  & 0xFFu;
    u32 db = (dst_hud >> 16u) & 0xFFu;
    u32 sr = src_scope & 0xFFu;
    u32 sg = (src_scope >> 8u)  & 0xFFu;
    u32 sb = (src_scope >> 16u) & 0xFFu;

    u32 half = oa_den >> 1u;
    u32 or8  = (dr * w_dst + sr * w_src + half) / oa_den;
    u32 og8  = (dg * w_dst + sg * w_src + half) / oa_den;
    u32 ob8  = (db * w_dst + sb * w_src + half) / oa_den;
    u32 oa8  = (oa_den + 127u) / 255u;
    if (or8 > 255u) or8 = 255u;
    if (og8 > 255u) og8 = 255u;
    if (ob8 > 255u) ob8 = 255u;
    if (oa8 > 255u) oa8 = 255u;
    return (oa8 << 24u) | (ob8 << 16u) | (og8 << 8u) | or8;
}

/* Map 8-bit luma -> IRE 0..1000 (0.1% IRE precision) */
static u32 y8_to_ire10(u8 y8, wf_range_t range) {
    if (range == WF_RANGE_VIDEO) {
        if (y8 <= 16u)  return 0u;
        if (y8 >= 235u) return 1000u;
        return ((u32)(y8 - 16u) * 1000u + 109u) / 219u;
    }
    return ((u32)y8 * 1000u + 127u) / 255u;
}

/* Map 10-bit luma (0..1023) -> IRE 0..1000 (0.1% IRE precision) */
static u32 y10_to_ire10(u16 y10, wf_range_t range) {
    u32 y = (u32)(y10 & 0x03ffu);
    if (range == WF_RANGE_VIDEO) {
        if (y <= 64u)  return 0u;
        if (y >= 940u) return 1000u;
        return ((y - 64u) * 1000u + 438u) / 876u;
    }
    return (y * 1000u + 511u) / 1023u;
}

/* Convert IRE 0..1000 -> 15-bit MLUT_FCD threshold (0..0x7fff) */
static u16 ire10_to_y15(u32 ire10) {
    if (ire10 >= 1000u) return 0x7fffu;
    return (u16)((ire10 * 32767u + 500u) / 1000u);
}

static u32 pack_band(u32 lo_ire10, u32 hi_ire10) {
    u32 lo = (u32)ire10_to_y15(lo_ire10);
    u32 hi = (u32)ire10_to_y15(hi_ire10);
    return (hi << 16) | lo;
}

wf_phys_bank_t wf_classify_phys_bank(u64 phys, u64 min_bytes, u32 *out_cp_addr) {
    if (out_cp_addr) *out_cp_addr = 0u;
    if (phys == 0ULL || (phys & 0x3fULL) != 0ULL || min_bytes == 0ULL) {
        return WF_BANK_INVALID;
    }
    u64 end = phys + min_bytes;
    if (end < phys) return WF_BANK_INVALID;

    if (phys >= 0x400000000ULL && end <= 0x500000000ULL) {
        return WF_BANK_LINUX_DRAM;
    }
    if (phys >= 0x500000000ULL && end <= 0x57e000000ULL) {
        /* cpapp 0x00cee7b0[0] / 0x00ceeeb0[0]: 0x5_00000000 -> CP 0x80000000 (size 0x7e000000) */
        if (out_cp_addr) *out_cp_addr = (u32)(0x80000000ULL + (phys - 0x500000000ULL));
        return WF_BANK_CP_DRAM_5G;
    }
    if (phys >= 0x800000000ULL && end <= 0x880000000ULL) {
        /* cpapp 0x00cee7b0[1] / 0x00ceeeb0[1]: 0x8_00000000 -> CP 0x00000000 (size 0x80000000) */
        if (out_cp_addr) *out_cp_addr = (u32)(phys - 0x800000000ULL);
        return WF_BANK_CP_DRAM_8G;
    }
    return WF_BANK_INVALID;
}

wf_vph_status_t wf_parse_and_validate_vph_desc(
    const u8 *raw_98b, u32 stride_pixels, wf_vph_desc_t *out)
{
    if (!raw_98b || !out) return WF_VPH_ERR_NULL;

    out->y_phys        = rd_u64(raw_98b + 0x00u);
    out->width         = rd_u16(raw_98b + 0x08u);
    out->height        = rd_u16(raw_98b + 0x0au);
    out->crop_x        = rd_u16(raw_98b + 0x0cu);
    out->crop_y        = rd_u16(raw_98b + 0x0eu);
    out->crop_w        = rd_u16(raw_98b + 0x10u);
    out->crop_h        = rd_u16(raw_98b + 0x12u);
    out->dcd           = rd_u32(raw_98b + 0x30u);
    out->wordlen       = rd_u32(raw_98b + 0x34u);
    out->dcd_comp_rate = rd_u32(raw_98b + 0x38u);
    out->color_flag    = rd_u32(raw_98b + 0x3cu);
    out->aspect        = rd_u32(raw_98b + 0x4cu);
    out->yrange_cs     = rd_u32(raw_98b + 0x50u);
    out->output_dev    = rd_u32(raw_98b + 0x68u);
    out->dst_x         = rd_u16(raw_98b + 0x6cu);
    out->dst_y         = rd_u16(raw_98b + 0x6eu);
    out->dst_w         = rd_u16(raw_98b + 0x70u);
    out->dst_h         = rd_u16(raw_98b + 0x72u);
    out->bank          = WF_BANK_INVALID;
    out->cp_addr       = 0u;
    out->row_bytes_min = 0u;

    /* Guard 1: DCD compression MUST be OFF */
    if (out->dcd != 0u) return WF_VPH_ERR_DCD_ACTIVE;

    /* Guard 2: Bit depth MUST be 8-bit (0) or 10-bit (1) */
    if (out->wordlen > 1u) return WF_VPH_ERR_BAD_BITS;

    /* Guard 3: Dimensions MUST be sane LiveView bounds (even width for UYVY macropixels) */
    if (out->width < 320u || out->width > 1920u || (out->width & 1u) != 0u ||
        out->height < 180u || out->height > 1280u) {
        return WF_VPH_ERR_BAD_DIMS;
    }

    /* Guard 4: Stride MUST cover width */
    if (stride_pixels != 0u && stride_pixels < (u32)out->width) {
        return WF_VPH_ERR_BAD_STRIDE;
    }

    /* Live silicon verified: 8-bit packed UYVY = 2 B/px; 10-bit unpacked = 4 B/px */
    u32 bpp = (out->wordlen == 1u) ? 4u : 2u;
    out->row_bytes_min = (u32)out->width * bpp;

    /* Guard 5: Physical address MUST be 64-byte aligned and inside a known DRAM bank */
    u64 min_bytes = (u64)out->row_bytes_min * (u64)out->height;
    u32 cp_addr = 0u;
    wf_phys_bank_t bank = wf_classify_phys_bank(out->y_phys, min_bytes, &cp_addr);
    if (bank == WF_BANK_INVALID) return WF_VPH_ERR_BAD_PHYS;
    out->bank    = bank;
    out->cp_addr = cp_addr;

    return WF_VPH_OK;
}

static int wf_try_validate_prc_level(const u8 *lvl_16b, u32 level, wf_prc_desc_t *out) {
    u64 phys     = rd_u64(lvl_16b + 0x00u);
    u16 canvas_w = rd_u16(lvl_16b + 0x08u);
    u16 height   = rd_u16(lvl_16b + 0x0au);
    u16 valid_w  = rd_u16(lvl_16b + 0x0cu);
    u16 valid_h  = rd_u16(lvl_16b + 0x0eu);

    if (valid_w < 160u || valid_w > canvas_w || canvas_w > 1280u) return 0;
    if ((valid_w & 1u) != 0u || (canvas_w & 1u) != 0u) return 0;
    if (valid_h < 90u || valid_h > height || height > 720u) return 0;

    u32 row_stride = (u32)canvas_w * 2u; /* 8-bit packed UYVY, 2 B/px */
    u64 min_bytes  = (u64)row_stride * (u64)valid_h;
    u32 cp_addr    = 0u;
    wf_phys_bank_t bank = wf_classify_phys_bank(phys, min_bytes, &cp_addr);
    if (bank == WF_BANK_INVALID) return 0;

    out->y_phys           = phys;
    out->valid_w          = valid_w;
    out->valid_h          = valid_h;
    out->canvas_w         = canvas_w;
    out->height           = height;
    out->row_stride_bytes = row_stride;
    out->level            = level;
    out->bank             = bank;
    out->cp_addr          = cp_addr;
    return 1;
}

wf_prc_status_t wf_parse_prc_slot_pref(
    const u8 *slot_buf, u32 slot_bytes, u32 prefer_l0, wf_prc_desc_t *out)
{
    if (!slot_buf || !out || slot_bytes < WF_PRC_LEVELS * WF_PRC_LEVEL_BYTES) {
        return WF_PRC_ERR_NULL;
    }

    out->y_phys           = 0ULL;
    out->valid_w          = 0u;
    out->valid_h          = 0u;
    out->canvas_w         = 0u;
    out->height           = 0u;
    out->row_stride_bytes = 0u;
    out->level            = 0u;
    out->frame_seq        = (slot_bytes >= 0x54u) ? rd_u32(slot_buf + 0x50u) : 0u;
    out->frame_id         = (slot_bytes >= 0x5cu) ? rd_u32(slot_buf + 0x58u) : 0u;
    out->bank             = WF_BANK_INVALID;
    out->cp_addr          = 0u;

    u32 first_lvl  = prefer_l0 ? 0u : 1u;
    u32 second_lvl = prefer_l0 ? 1u : 0u;
    if (wf_try_validate_prc_level(slot_buf + first_lvl * WF_PRC_LEVEL_BYTES, first_lvl, out)) {
        return WF_PRC_OK;
    }
    if (wf_try_validate_prc_level(slot_buf + second_lvl * WF_PRC_LEVEL_BYTES, second_lvl, out)) {
        return WF_PRC_OK;
    }
    return WF_PRC_ERR_NO_LVL;
}

wf_prc_status_t wf_parse_prc_slot(
    const u8 *slot_buf, u32 slot_bytes, wf_prc_desc_t *out)
{
    /* Wave 11: Prefer full-resolution PRC L0 (640x360 16:9 / 640x426 3:2 Open Gate, 1280 B/row)
       for 2x horizontal False Color & Waveform sharpness, falling back cleanly to L1 (320x180/213). */
    return wf_parse_prc_slot_pref(slot_buf, slot_bytes, 1u, out);
}

wf_prc_status_t wf_parse_prc_adam_ring_pref(
    const u8 *adam_raw, u32 raw_bytes, u32 prefer_l0, wf_prc_desc_t *out)
{
    if (!adam_raw || !out || raw_bytes < WF_PRC_ADAM_SPAN_BYTES) {
        return WF_PRC_ERR_NULL;
    }
    u32 widx = rd_u32(adam_raw + WF_PRC_ADAM_WIDX_OFF);
    if (widx >= 4u) return WF_PRC_ERR_WIDX;

    u32 latest = (widx + 3u) & 3u;
    const u8 *slot = adam_raw + WF_PRC_ADAM_RING_OFF + latest * WF_PRC_SLOT_BYTES;
    return wf_parse_prc_slot_pref(slot, WF_PRC_SLOT_BYTES, prefer_l0, out);
}

wf_prc_status_t wf_parse_prc_adam_ring(
    const u8 *adam_raw, u32 raw_bytes, wf_prc_desc_t *out)
{
    return wf_parse_prc_adam_ring_pref(adam_raw, raw_bytes, 1u, out);
}

wf_prc_status_t wf_parse_prc_lc_desc_pref(
    const u8 *lc_raw, u32 raw_bytes, u32 prefer_l0, wf_prc_desc_t *out)
{
    if (!lc_raw || !out || raw_bytes < WF_PRC_LC_SPAN_BYTES) {
        return WF_PRC_ERR_NULL;
    }
    return wf_parse_prc_slot_pref(lc_raw, raw_bytes, prefer_l0, out);
}

wf_prc_status_t wf_parse_prc_lc_desc(
    const u8 *lc_raw, u32 raw_bytes, wf_prc_desc_t *out)
{
    return wf_parse_prc_lc_desc_pref(lc_raw, raw_bytes, 1u, out);
}

u32 wf_is_movie_liveview_screen_id(u32 sid) {
    if (sid < 25u) {
        return ((WF_LIVEVIEW_SID_MASK >> sid) & 1u);
    }
    /* scr7199_0001 (225) & scr7199_0001_evf (226): Var. Shutter / Anti-Flicker LiveView (update_by_movie_layout) */
    if (sid == 225u || sid == 226u) {
        return 1u;
    }
    return 0u;
}

u32 wf_resolve_scrmgr_top_sid(const volatile u64 *view9,
                              const volatile u64 *ctrl3,
                              const volatile u32 *sid3)
{
    if (!view9 || !ctrl3 || !sid3) return 0x4b7u;
    if (ctrl3[2] != 0ULL || view9[6] != 0ULL || view9[7] != 0ULL || view9[8] != 0ULL) {
        u32 s2 = sid3[2];
        return (s2 < 0x4b7u && wf_is_movie_liveview_screen_id(s2) == 0u) ? s2 : 0x4b7u;
    }
    if (ctrl3[1] != 0ULL || view9[3] != 0ULL || view9[4] != 0ULL || view9[5] != 0ULL) {
        u32 s1 = sid3[1];
        return (s1 < 0x4b7u && wf_is_movie_liveview_screen_id(s1) == 0u) ? s1 : 0x31au;
    }
    if (view9[2] != 0ULL || view9[1] != 0ULL) {
        u32 s0 = sid3[0];
        return (s0 < 0x4b7u && wf_is_movie_liveview_screen_id(s0) == 0u) ? s0 : 0x2e1u;
    }
    if (ctrl3[0] != 0ULL) {
        return sid3[0];
    }
    return 0x4b7u;
}

u32 wf_should_render_osd(u32 appfw_sysmode, u32 is_movie_liveview_screen, wf_mode_t mode) {
    if (mode == WF_MODE_OFF || (u32)mode > (u32)WF_MODE_MAX) return 0u;
    /* APPFW_SYSTEM_MODE (appFw + 0x07e5d428): 3 = Movie, 2 = Stills (1 = Playback, 4 = USB).
       Wave 17: EL Zone S-Log3 and 650 nm Astro Night Red work in BOTH Movie (3) and Stills (2)! */
    if (mode == WF_MODE_EL_ZONE || mode == WF_MODE_ASTRO_RED ||
        mode == WF_MODE_ETTR_LIVE || mode == WF_MODE_ETTR_SNAP) {
        if (appfw_sysmode != 3u && appfw_sysmode != 2u) return 0u;
    } else {
        if (appfw_sysmode != 3u) return 0u;
    }
    if (is_movie_liveview_screen == 0u) return 0u;
    return 1u;
}

u32 wf_detect_uyvy_row_stride(
    const u8 *head_buf, u32 head_bytes, u32 width, u32 wordlen, u32 *out_locked)
{
    if (out_locked) *out_locked = 0u;
    if (width < 320u || width > 1920u || wordlen > 1u) return 0u;

    u32 bpp  = (wordlen == 1u) ? 4u : 2u;
    u32 base = width * bpp;
    u32 cands[3];
    cands[0] = (base + 63u)  & ~63u;   /* 64B-aligned  (2880 B for 1440x1080 8-bit) */
    cands[1] = (base + 127u) & ~127u;  /* 128B-aligned (2944 B = 1472*2 for 1440x1080) */
    cands[2] = (base + 255u) & ~255u;  /* 256B-aligned (3072 B = 1536*2 for 1440x1080) */

    /* When width*bpp is already 256B-aligned (e.g. 640, 1280, 1920), all 3 coincide! */
    if (cands[0] == cands[1] && cands[1] == cands[2]) {
        if (out_locked) *out_locked = 1u;
        return cands[0];
    }

    /* Need at least 3 rows at largest candidate stride to compare row0-row1 & row1-row2 */
    if (!head_buf || wordlen != 0u || head_bytes < 2u * cands[2] + base) {
        return cands[0];
    }

    u32 sads[3];
    for (u32 ci = 0u; ci < 3u; ci++) {
        u32 stride = cands[ci];
        u32 sad = 0u;
        const u8 *r0 = head_buf;
        const u8 *r1 = head_buf + stride;
        const u8 *r2 = head_buf + 2u * stride;
        /* Compare odd-indexed Y samples across full row (step 2 pixels = 4 bytes) */
        for (u32 x = 0u; x < width; x += 2u) {
            u32 off = x * 2u + 1u;
            int y0 = (int)r0[off];
            int y1 = (int)r1[off];
            int y2 = (int)r2[off];
            sad += (u32)abs_i(y0 - y1);
            sad += (u32)abs_i(y1 - y2);
        }
        sads[ci] = sad;
    }

    /* Find best and second-best distinct candidates */
    u32 best_i = 0u;
    for (u32 ci = 1u; ci < 3u; ci++) {
        if (cands[ci] != cands[best_i] && sads[ci] < sads[best_i]) {
            best_i = ci;
        }
    }
    u32 second_sad = 0xFFFFFFFFu;
    for (u32 ci = 0u; ci < 3u; ci++) {
        if (cands[ci] != cands[best_i] && sads[ci] < second_sad) {
            second_sad = sads[ci];
        }
    }

    /* Require clear vertical-coherence separation (>20% better and >= width total SAD margin) */
    if (second_sad != 0xFFFFFFFFu &&
        second_sad > sads[best_i] + width &&
        sads[best_i] * 5u < second_sad * 4u) {
        if (out_locked) *out_locked = 1u;
        return cands[best_i];
    }

    return cands[0];
}

/* ========================================================================
 * Waveform Density Shading
 * ======================================================================== */

static void wf_shade_density_buffer(
    const u8 *density_256x128, u32 slog3_guides, wf_pixfmt_t fmt, u32 *out_256x128)
{
    /* Graticule rows: 100%, 94% (S-Log3 clip) or 90%, 70%, 41% (S-Log3 18% grey) or 50%, 0% */
    const u32 r_top  = 0u;
    const u32 r_clip = slog3_guides ? 8u  : 13u;
    const u32 r_hi   = 38u;
    const u32 r_mid  = slog3_guides ? 75u : 64u;
    const u32 r_bot  = WF_H - 1u;

    for (u32 wy = 0u; wy < WF_H; wy++) {
        u32 is_clip_line = (wy == r_clip);
        u32 is_mid_line  = (wy == r_mid);
        u32 is_std_line  = (wy == r_top || wy == r_hi || wy == r_bot);

        for (u32 wx = 0u; wx < WF_W; wx++) {
            u32 idx = wy * WF_W + wx;
            u32 cnt = (u32)density_256x128[idx];
            u32 px;

            if (cnt == 0u) {
                if (wx == 0u || wx == WF_W - 1u || wy == 0u || wy == WF_H - 1u) {
                    px = pack_rgba(0x80u, 0x80u, 0x80u, 0xD0u, fmt);
                } else if (is_clip_line && ((wx & 3u) < 2u)) {
                    px = pack_rgba(0xFFu, 0x40u, 0x40u, 0xC8u, fmt);
                } else if (is_mid_line && ((wx & 3u) < 2u)) {
                    px = pack_rgba(0x40u, 0xE0u, 0x60u, 0xC8u, fmt);
                } else if (is_std_line && ((wx & 3u) == 0u)) {
                    px = pack_rgba(0x90u, 0x90u, 0x90u, 0xB0u, fmt);
                } else {
                    px = pack_rgba(0x08u, 0x0Au, 0x0Cu, 0xA0u, fmt);
                }
            } else {
                u32 v = 88u + cnt * 22u;
                if (v > 255u) v = 255u;
                if (wy <= r_clip) {
                    px = pack_rgba(255u, 255u - (v >> 1), 32u, 0xFFu, fmt);
                } else if (wy >= WF_H - 4u) {
                    px = pack_rgba(48u, v >> 1, v, 0xFFu, fmt);
                } else {
                    u32 r = (v > 200u) ? (v - 140u) : (v >> 3);
                    u32 g = v;
                    u32 b = (v > 180u) ? (v - 60u) : (v >> 1);
                    px = pack_rgba(r, g, b, 0xF8u, fmt);
                }
            }
            out_256x128[idx] = px;
        }
    }
}

/* ========================================================================
 * Packed 8-Bit UYVY (Cb, Y0, Cr, Y1) Renderers
 * ======================================================================== */

void wf_render_uyvy8_waveform_to_fmt(
    const u8 *uyvy_rows, u32 src_w, u32 num_rows, u32 row_stride_bytes,
    wf_range_t range, u32 slog3_guides, wf_pixfmt_t fmt,
    u8 *density_256x128, u32 *out_256x128)
{
    if (!uyvy_rows || !density_256x128 || !out_256x128 ||
        src_w < 2u || num_rows == 0u || row_stride_bytes < src_w * 2u) {
        return;
    }

    for (u32 i = 0u; i < WF_W * WF_H; i++) {
        density_256x128[i] = 0u;
    }

    u32 y_step = (num_rows > 128u) ? (num_rows / 128u) : 1u;
    u32 x_step = (src_w > 640u) ? (src_w / 512u) : 1u;

    for (u32 sy = 0u; sy < num_rows; sy += y_step) {
        const u8 *row = uyvy_rows + sy * row_stride_bytes;
        for (u32 sx = 0u; sx < src_w; sx += x_step) {
            /* UYVY layout: pixel sx luma Y is ALWAYS at odd byte offset (sx * 2 + 1) */
            u8 y8 = row[sx * 2u + 1u];
            u32 wx = (sx * WF_W) / src_w;
            if (wx >= WF_W) wx = WF_W - 1u;
            u32 ire10 = y8_to_ire10(y8, range);
            u32 wy = (WF_H - 1u) - ((ire10 * (WF_H - 1u) + 500u) / 1000u);
            u32 idx = wy * WF_W + wx;
            u8 c = density_256x128[idx];
            if (c < 255u) density_256x128[idx] = (u8)(c + 1u);
        }
    }

    wf_shade_density_buffer(density_256x128, slog3_guides, fmt, out_256x128);
}

/* Check if (px, py) lies on the 1-px border of a 7x7 target box centered at (tx, ty) */
static u32 vs_on_target_box(int px, int py, int tx, int ty) {
    int dx = abs_i(px - tx);
    int dy = abs_i(py - ty);
    if (dx <= 3 && dy <= 3 && (dx == 3 || dy == 3)) return 1u;
    return 0u;
}

void wf_render_uyvy8_vectorscope_to_fmt(
    const u8 *uyvy_rows, u32 src_w, u32 num_rows, u32 row_stride_bytes,
    wf_pixfmt_t fmt, u8 *density_160x160, u32 *out_160x160)
{
    if (!uyvy_rows || !density_160x160 || !out_160x160 ||
        src_w < 2u || num_rows == 0u || row_stride_bytes < src_w * 2u) {
        return;
    }

    for (u32 i = 0u; i < VS_W * VS_H; i++) {
        density_160x160[i] = 0u;
    }

    /* Sample macropixels (4 bytes = [Cb, Y0, Cr, Y1]) uniformly across width & rows */
    u32 mp_w   = src_w >> 1;
    u32 y_step = (num_rows > 128u) ? (num_rows / 128u) : 1u;
    u32 m_step = (mp_w > 320u) ? (mp_w / 256u) : 1u;

    for (u32 sy = 0u; sy < num_rows; sy += y_step) {
        const u8 *row = uyvy_rows + sy * row_stride_bytes;
        for (u32 mp = 0u; mp < mp_w; mp += m_step) {
            u32 off = mp * 4u;
            int u = (int)row[off + 0u] - 128; /* Cb: -128..+127 */
            int v = (int)row[off + 2u] - 128; /* Cr: -128..+127 */
            /* Map +-112 (video chroma excursion) -> +-70 px around center (80, 80) */
            int vx = 80 + (u * 70) / 112;
            int vy = 80 - (v * 70) / 112;
            if (vx < 1) vx = 1;
            if (vx > (int)(VS_W - 2u)) vx = (int)(VS_W - 2u);
            if (vy < 1) vy = 1;
            if (vy > (int)(VS_H - 2u)) vy = (int)(VS_H - 2u);
            u32 idx = (u32)vy * VS_W + (u32)vx;
            u8 c = density_160x160[idx];
            if (c < 255u) density_160x160[idx] = (u8)(c + 1u);
        }
    }

    /* Shade 160x160 Vectorscope panel with 75%/100% rings, 123 deg Skin-Tone I-line, & 6 Rec.709 targets */
    for (u32 py = 0u; py < VS_H; py++) {
        int dy = (int)py - 80;
        for (u32 px = 0u; px < VS_W; px++) {
            int dx = (int)px - 80;
            int r2 = dx * dx + dy * dy;
            u32 idx = py * VS_W + px;
            u32 cnt = (u32)density_160x160[idx];
            u32 col;

            if (cnt > 0u) {
                /* Broadcast colorized chroma trace using integer BT.709 YCbCr -> RGB */
                int u = (dx * 112) / 70;
                int v = (-dy * 112) / 70;
                int boost = (int)(130u + (cnt > 12u ? 120u : cnt * 10u));
                u32 r = clamp_u8_i(boost + ((v * 403) >> 8));
                u32 g = clamp_u8_i(boost - ((u * 48 + v * 120) >> 8));
                u32 b = clamp_u8_i(boost + ((u * 475) >> 8));
                col = pack_rgba(r, g, b, 0xFAu, fmt);
            } else if (px == 0u || px == VS_W - 1u || py == 0u || py == VS_H - 1u) {
                col = pack_rgba(0x80u, 0x80u, 0x80u, 0xD0u, fmt);
            } else if (vs_on_target_box((int)px, (int)py, 68, 28)) {
                col = pack_rgba(0xFFu, 0x40u, 0x40u, 0xE0u, fmt); /* Rec.709 75% Red */
            } else if (vs_on_target_box((int)px, (int)py, 120, 32)) {
                col = pack_rgba(0xF0u, 0x48u, 0xE8u, 0xE0u, fmt); /* Rec.709 75% Magenta */
            } else if (vs_on_target_box((int)px, (int)py, 132, 85)) {
                col = pack_rgba(0x48u, 0x80u, 0xFFu, 0xE0u, fmt); /* Rec.709 75% Blue */
            } else if (vs_on_target_box((int)px, (int)py, 92, 132)) {
                col = pack_rgba(0x38u, 0xE8u, 0xF0u, 0xE0u, fmt); /* Rec.709 75% Cyan */
            } else if (vs_on_target_box((int)px, (int)py, 40, 128)) {
                col = pack_rgba(0x38u, 0xE8u, 0x58u, 0xE0u, fmt); /* Rec.709 75% Green */
            } else if (vs_on_target_box((int)px, (int)py, 28, 75)) {
                col = pack_rgba(0xF8u, 0xE0u, 0x30u, 0xE0u, fmt); /* Rec.709 75% Yellow */
            } else if (dx <= 0 && dy <= 0 && r2 <= 72 * 72 &&
                       abs_i(dx * 84 - dy * 54) <= 52) {
                /* 123 deg Skin-Tone I-Line (upper-left quadrant: cos(123)=-0.545, sin(123)=+0.839) */
                col = pack_rgba(0xFFu, 0xB8u, 0x48u, 0xD8u, fmt);
            } else if (r2 >= 69 * 69 && r2 <= 71 * 71) {
                /* Outer 100% Rec.709 circle */
                col = pack_rgba(0x90u, 0x94u, 0x9Cu, 0xB8u, fmt);
            } else if (r2 >= 51 * 51 && r2 <= 53 * 53 && (((px + py) & 3u) < 2u)) {
                /* Inner 75% Rec.709 dashed circle */
                col = pack_rgba(0x68u, 0x70u, 0x78u, 0xA8u, fmt);
            } else if ((dx == 0 || dy == 0) && r2 <= 70 * 70 && (((px ^ py) & 3u) == 0u)) {
                /* Dotted Cb/Cr axes */
                col = pack_rgba(0x78u, 0x7Cu, 0x82u, 0xA8u, fmt);
            } else if (r2 <= 74 * 74) {
                /* Translucent obsidian scope face */
                col = pack_rgba(0x08u, 0x0Au, 0x0Cu, 0xA4u, fmt);
            } else {
                /* Slightly lighter outer panel corner */
                col = pack_rgba(0x06u, 0x08u, 0x0Au, 0x80u, fmt);
            }

            out_160x160[idx] = col;
        }
    }
}

static void wf_shade_histogram_bins(
    const u32 *bins_256, u32 slog3_guides, wf_pixfmt_t fmt, u32 *out_256x128)
{
    u32 max_bin = 1u;
    for (u32 x = 0u; x < WF_W; x++) {
        if (bins_256[x] > max_bin) max_bin = bins_256[x];
    }

    const u32 c_mid  = slog3_guides ? 105u : 128u;
    const u32 c_clip = slog3_guides ? 240u : 230u;
    const u32 c_low  = 8u;

    for (u32 wy = 0u; wy < WF_H; wy++) {
        u32 row_from_bottom = (WF_H - 1u) - wy;
        for (u32 wx = 0u; wx < WF_W; wx++) {
            u32 h = (bins_256[wx] * (WF_H - 6u)) / max_bin;
            u32 px;
            if (wx == 0u || wx == WF_W - 1u || wy == 0u || wy == WF_H - 1u) {
                px = pack_rgba(0x80u, 0x80u, 0x80u, 0xD0u, fmt);
            } else if (row_from_bottom > 0u && row_from_bottom <= h) {
                if (wx >= c_clip) {
                    px = pack_rgba(0xFFu, 0x38u, 0x38u, 0xF8u, fmt);
                } else if (wx <= c_low) {
                    px = pack_rgba(0x38u, 0x90u, 0xFFu, 0xF8u, fmt);
                } else if (row_from_bottom == h) {
                    px = pack_rgba(0xF0u, 0xFFu, 0xF4u, 0xFFu, fmt);
                } else {
                    px = pack_rgba(0xC8u, 0xD8u, 0xE0u, 0xD8u, fmt);
                }
            } else if (wx == c_clip && ((wy & 3u) < 2u)) {
                px = pack_rgba(0xFFu, 0x40u, 0x40u, 0xC8u, fmt);
            } else if (wx == c_mid && ((wy & 3u) < 2u)) {
                px = pack_rgba(0x40u, 0xE0u, 0x60u, 0xC8u, fmt);
            } else if ((wx == 64u || wx == 192u) && ((wy & 3u) == 0u)) {
                px = pack_rgba(0x88u, 0x88u, 0x88u, 0xA0u, fmt);
            } else {
                px = pack_rgba(0x08u, 0x0Au, 0x0Cu, 0xA0u, fmt);
            }
            out_256x128[wy * WF_W + wx] = px;
        }
    }
}

void wf_render_uyvy8_histogram_to_fmt(
    const u8 *uyvy_rows, u32 src_w, u32 num_rows, u32 row_stride_bytes,
    wf_range_t range, u32 slog3_guides, wf_pixfmt_t fmt,
    u32 *bins_256, u32 *out_256x128)
{
    if (!uyvy_rows || !bins_256 || !out_256x128 ||
        src_w < 2u || num_rows == 0u || row_stride_bytes < src_w * 2u) {
        return;
    }
    for (u32 i = 0u; i < WF_W; i++) bins_256[i] = 0u;

    u32 y_step = (num_rows > 128u) ? (num_rows / 128u) : 1u;
    u32 x_step = (src_w > 640u) ? (src_w / 512u) : 1u;

    for (u32 sy = 0u; sy < num_rows; sy += y_step) {
        const u8 *row = uyvy_rows + sy * row_stride_bytes;
        for (u32 sx = 0u; sx < src_w; sx += x_step) {
            u8 y8 = row[sx * 2u + 1u];
            u32 ire10 = y8_to_ire10(y8, range);
            u32 bin = (ire10 * 255u + 500u) / 1000u;
            if (bin > 255u) bin = 255u;
            bins_256[bin]++;
        }
    }
    wf_shade_histogram_bins(bins_256, slog3_guides, fmt, out_256x128);
}

void fc_render_uyvy8_to_fmt(
    const u8 *uyvy_rows, u32 src_w, u32 num_rows, u32 row_stride_bytes,
    u32 dst_w, u32 dst_h, fc_profile_t profile, u8 alpha, wf_pixfmt_t fmt,
    u32 *out_px)
{
    if (!uyvy_rows || !out_px || src_w < 2u || num_rows == 0u ||
        row_stride_bytes < src_w * 2u || dst_w == 0u || dst_h == 0u) {
        return;
    }

    /* Precompute 256-entry LUT once per frame -> 0 divisions & 0 branches per pixel! */
    u32 lut[256];
    for (u32 y = 0u; y < 256u; y++) {
        lut[y] = fc_luma8_to_fmt((u8)y, profile, alpha, fmt);
    }

    /* Fast 1:1 horizontal path when dst_w == src_w (e.g. PRC L1 320px -> 320x196 or L0 640px -> 640x196!) */
    if (dst_w == src_w) {
        for (u32 dy = 0u; dy < dst_h; dy++) {
            u32 sy = (dy * num_rows) / dst_h;
            if (sy >= num_rows) sy = num_rows - 1u;
            const u8 *row = uyvy_rows + sy * row_stride_bytes;
            u32 *dst = out_px + dy * dst_w;
            u32 dx = 0u;
            for (; dx + 4u <= dst_w; dx += 4u) {
                dst[dx + 0u] = lut[row[(dx + 0u) * 2u + 1u]];
                dst[dx + 1u] = lut[row[(dx + 1u) * 2u + 1u]];
                dst[dx + 2u] = lut[row[(dx + 2u) * 2u + 1u]];
                dst[dx + 3u] = lut[row[(dx + 3u) * 2u + 1u]];
            }
            for (; dx < dst_w; dx++) {
                dst[dx] = lut[row[dx * 2u + 1u]];
            }
        }
        return;
    }

    /* Fast 2x horizontal path when dst_w == src_w * 2 */
    if (dst_w == src_w * 2u) {
        for (u32 dy = 0u; dy < dst_h; dy++) {
            u32 sy = (dy * num_rows) / dst_h;
            if (sy >= num_rows) sy = num_rows - 1u;
            const u8 *row = uyvy_rows + sy * row_stride_bytes;
            u32 *dst = out_px + dy * dst_w;
            for (u32 sx = 0u; sx < src_w; sx++) {
                u32 px = lut[row[sx * 2u + 1u]];
                dst[sx * 2u + 0u] = px;
                dst[sx * 2u + 1u] = px;
            }
        }
        return;
    }

    for (u32 dy = 0u; dy < dst_h; dy++) {
        u32 sy = (dy * num_rows) / dst_h;
        if (sy >= num_rows) sy = num_rows - 1u;
        const u8 *row = uyvy_rows + sy * row_stride_bytes;
        u32 *dst = out_px + dy * dst_w;
        for (u32 dx = 0u; dx < dst_w; dx++) {
            u32 sx = (dx * src_w) / dst_w;
            if (sx >= src_w) sx = src_w - 1u;
            dst[dx] = lut[row[sx * 2u + 1u]];
        }
    }
}

/* ========================================================================
 * On-Screen Reference Cinema IRE Scale Legend Bar (`0 | 18 | 41 | 55 | 70 | 85 | 95+`)
 * ======================================================================== */

/* 3x5 bitmap glyphs ('0'..'9', '+', '.', '%', 'R', 'G', 'B', 'S', 'O', 'K', '-') packed in 15 bits (row 0@[14:12] .. row 4@[2:0]) */
#define FC_GLYPH_COUNT 20u
#define FC_GLYPH_PLUS  10u
#define FC_GLYPH_DOT   11u
#define FC_GLYPH_PCT   12u
#define FC_GLYPH_R     13u
#define FC_GLYPH_G     14u
#define FC_GLYPH_B     15u
#define FC_GLYPH_S     16u
#define FC_GLYPH_O     17u
#define FC_GLYPH_K     18u
#define FC_GLYPH_MINUS 19u

static const u16 FC_GLYPHS_3X5[FC_GLYPH_COUNT] = {
    0x7B6Fu, /*  0: '0' */
    0x2C97u, /*  1: '1' */
    0x73E7u, /*  2: '2' */
    0x73CFu, /*  3: '3' */
    0x5BC9u, /*  4: '4' */
    0x79CFu, /*  5: '5' */
    0x79EFu, /*  6: '6' */
    0x7292u, /*  7: '7' */
    0x7BEFu, /*  8: '8' */
    0x7BCFu, /*  9: '9' */
    0x05D0u, /* 10: '+' */
    0x0002u, /* 11: '.' */
    0x52A5u, /* 12: '%' */
    0x6BADu, /* 13: 'R' */
    0x396Bu, /* 14: 'G' */
    0x6BAEu, /* 15: 'B' */
    0x388Eu, /* 16: 'S' */
    0x2B6Au, /* 17: 'O' */
    0x5BADu, /* 18: 'K' */
    0x01C0u, /* 19: '-' */
};

static void fc_draw_glyph_3x5(
    u32 *out_px, u32 dst_w, u32 dst_h, u32 gx, u32 gy, u32 glyph_idx, u32 x_scale, u32 col)
{
    if (glyph_idx >= FC_GLYPH_COUNT || x_scale == 0u) return;
    u16 bits = FC_GLYPHS_3X5[glyph_idx];
    for (u32 r = 0u; r < 5u; r++) {
        u32 py = gy + r;
        if (py >= dst_h) break;
        u32 row_bits = ((u32)bits >> ((4u - r) * 3u)) & 7u;
        for (u32 c = 0u; c < 3u; c++) {
            if (((row_bits >> (2u - c)) & 1u) != 0u) {
                for (u32 s = 0u; s < x_scale; s++) {
                    u32 px = gx + c * x_scale + s;
                    if (px < dst_w) out_px[py * dst_w + px] = col;
                }
            }
        }
    }
}

u32 wf_decode_og_mode(u32 og_reg_word, u32 line_a_word) {
    if ((og_reg_word & 0xFFFF0000u) == 0x4F470000u) {
        u32 idx = og_reg_word & 0xFFFFu;
        return (idx <= 5u) ? idx : 0u;
    }
    if (og_reg_word == 0u) {
        /* Single-mode Open Gate profile (no og_menu): cpapp Line A == 0 -> 3:2 Open Gate (Mode 1) */
        return (line_a_word == 0u) ? 1u : 0u;
    }
    return 0u;
}

wf_panel_kind_t wf_panel_kind_from_display_output(
    u32 prm_display_output, u32 bmp_w, u32 bmp_h, u32 sid)
{
    if (bmp_w > 0u && bmp_h > 0u && bmp_w * 9u == bmp_h * 16u) {
        return WF_PANEL_HDMI;
    }
    if (prm_display_output == 2u) {
        return WF_PANEL_HDMI;
    }
    if (prm_display_output == 0u) {
        return WF_PANEL_EVF;
    }
    if (prm_display_output == 1u) {
        return WF_PANEL_LCD;
    }
    /* Defensive fallback if PRM_display_output is unavailable/unknown */
    if (sid == 1u || sid == 4u || sid == 10u || sid == 13u ||
        sid == 18u || sid == 19u || sid == 20u || sid == 24u || sid == 226u) {
        return WF_PANEL_EVF;
    }
    return WF_PANEL_LCD;
}

void wf_compute_active_viewport(
    u32 og_mode, u32 dsq_word, wf_panel_kind_t panel, u32 bmp_w, u32 bmp_h, wf_rect_t *out)
{
    if (!out) return;
    if (bmp_w == 0u || bmp_h == 0u) {
        out->x = 0u; out->y = 0u; out->w = 0u; out->h = 0u;
        return;
    }

    /* Base Movie active aspect ratio (N / D = height / width), matching evffill_c2_v1 CAVE2 */
    u32 n_base, d_base;
    if (og_mode == 1u || og_mode == 2u) {
        n_base = 2u; d_base = 3u;   /* 3:2 Open Gate (4K / 5.7K) */
    } else if (og_mode >= 3u && og_mode <= 5u) {
        n_base = 5u; d_base = 12u;  /* 2.4:1 CinemaScope (4K / 5.7K / 4K 60p) */
    } else {
        n_base = 9u; d_base = 16u;  /* Off 16:9 */
    }

    /* Optional multiplicative Anamorphic De-Squeeze from DSQ_REG_CP (0x001157c0):
       byte 0 = mul_d, byte 1 = mul_n -> D' = D * mul_d, N' = N * mul_n */
    u32 mul_d = dsq_word & 0xFFu;
    u32 mul_n = (dsq_word >> 8u) & 0xFFu;
    if (mul_d == 0u || mul_n == 0u || mul_d > 64u || mul_n > 64u) {
        mul_d = 1u;
        mul_n = 1u;
    }
    u64 n_eff = (u64)n_base * (u64)mul_n;
    u64 d_eff = (u64)d_base * (u64)mul_d;

    /* Physical panel aspect ratio matching Sony Ver. 2.01 VDF virtual panels:
         LCD  : 1024x684 (3:2 physical rear LCD -> exact 16:9 vy=38 vh=404, 2.4:1 vy=90 vh=300)
         EVF  : 4:3 (1024x768 OLED EVF -> exact 3:2 vy=26 vh=428, 16:9 vy=60 vh=360, 2.4:1 vy=106 vh=268)
         HDMI : 16:9 (1920x1080 -> exact 3:2 vx=50 vw=540, 16:9 full, 2.4:1 vy=62 vh=356) */
    u64 pa_w, pa_h;
    if (panel == WF_PANEL_EVF) {
        pa_w = 4ULL; pa_h = 3ULL;
    } else if (panel == WF_PANEL_HDMI) {
        pa_w = 16ULL; pa_h = 9ULL;
    } else {
        pa_w = 1024ULL; pa_h = 684ULL;
    }

    u64 lhs = pa_w * n_eff;
    u64 rhs = pa_h * d_eff;

    /* Snap exact or <= 1% near-aspect match (e.g., 3:2 on 1024x684 LCD: 2048 vs 2052) to full-bleed! */
    if (rhs == lhs ||
        (rhs > lhs && (rhs - lhs) * 100ULL <= rhs) ||
        (lhs > rhs && (lhs - rhs) * 100ULL <= lhs)) {
        out->x = 0u; out->y = 0u; out->w = bmp_w; out->h = bmp_h;
        return;
    }

    if (rhs > lhs) {
        /* Content wider than panel -> letterbox (top/bottom black bars) */
        u64 diff = rhs - lhs;
        u32 vy = (u32)(((u64)bmp_h * diff + (rhs >> 1u)) / (2ULL * rhs));
        if (vy * 2u >= bmp_h) {
            vy = (bmp_h > 2u) ? ((bmp_h >> 1u) - 1u) : 0u;
        }
        u32 vh = bmp_h - 2u * vy;
        out->x = 0u;
        out->y = vy;
        out->w = bmp_w;
        out->h = (vh >= 2u) ? vh : bmp_h;
    } else {
        /* Content taller than panel -> pillarbox (left/right black bars, e.g. 3:2 on 16:9 HDMI) */
        u64 diff = lhs - rhs;
        u32 vx = (u32)(((u64)bmp_w * diff + (lhs >> 1u)) / (2ULL * lhs));
        if (vx * 2u >= bmp_w) {
            vx = (bmp_w > 2u) ? ((bmp_w >> 1u) - 1u) : 0u;
        }
        u32 vw = bmp_w - 2u * vx;
        out->x = vx;
        out->y = 0u;
        out->w = (vw >= 2u) ? vw : bmp_w;
        out->h = bmp_h;
    }
}

u32 wf_compute_ire_legend_y(const wf_rect_t *vp, u32 og_mode, u32 bmp_h) {
    if (bmp_h <= FC_LEGEND_H) return 0u;
    u32 base_y;
    if (vp) {
        u32 vp_bot_480 = (bmp_h == 480u) ? (vp->y + vp->h) : (((vp->y + vp->h) * 480u) / bmp_h);
        /* Tuck legend into lower black letterbox bar whenever video ends at/above y=392 (2.4:1 & deep DSQ) */
        base_y = (vp_bot_480 <= 392u) ? 394u : 414u;
    } else {
        base_y = (og_mode >= 3u && og_mode <= 5u) ? 394u : 414u;
    }
    u32 ly = (bmp_h == 480u) ? base_y : ((base_y * bmp_h) / 480u);
    if (ly + FC_LEGEND_H > bmp_h) ly = bmp_h - FC_LEGEND_H;
    return ly;
}

static void fc_draw_glyph_row_3x5(
    u32 *out_row, u32 row_w, u32 gx, u32 glyph_row, u32 glyph_idx, u32 x_scale, u32 col)
{
    if (glyph_idx >= FC_GLYPH_COUNT || glyph_row >= 5u || x_scale == 0u) return;
    u16 bits = FC_GLYPHS_3X5[glyph_idx];
    u32 row_bits = ((u32)bits >> ((4u - glyph_row) * 3u)) & 7u;
    for (u32 c = 0u; c < 3u; c++) {
        if (((row_bits >> (2u - c)) & 1u) != 0u) {
            for (u32 s = 0u; s < x_scale; s++) {
                u32 px = gx + c * x_scale + s;
                if (px < row_w) out_row[px] = col;
            }
        }
    }
}

void fc_render_ire_legend_row(
    u32 ry, fc_profile_t profile, wf_pixfmt_t fmt, u32 *out_row_352)
{
    if (!out_row_352 || ry >= FC_LEGEND_H) return;

    const u32 bar_w      = FC_LEGEND_W;
    const u32 pad_x      = 8u;
    const u32 grad_w     = bar_w - 2u * pad_x; /* 336 px */
    const u32 x_scale    = 2u;
    const u32 glyph_w    = 3u * x_scale;       /* 6 px */
    const u32 gap_w      = x_scale;            /* 2 px */

    const u32 col_bg     = pack_rgba(0x0Au, 0x0Cu, 0x10u, 0xFFu, fmt);
    const u32 col_border = pack_rgba(0x88u, 0x92u, 0xA0u, 0xFFu, fmt);
    const u32 col_white  = pack_rgba(0xFFu, 0xFFu, 0xFFu, 0xFFu, fmt);
    const u32 col_pass_a = pack_rgba(0x22u, 0x26u, 0x2Eu, 0xFFu, fmt);
    const u32 col_pass_b = pack_rgba(0x36u, 0x3Cu, 0x46u, 0xFFu, fmt);

    if (ry == 0u || ry == FC_LEGEND_H - 1u) {
        for (u32 rx = 0u; rx < bar_w; rx++) out_row_352[rx] = col_border;
        return;
    }

    out_row_352[0u]         = col_border;
    out_row_352[bar_w - 1u] = col_border;
    for (u32 rx = 1u; rx < bar_w - 1u; rx++) out_row_352[rx] = col_bg;

    /* Rows 3..8: 6px tall 0..100% IRE False Color / IRE Spectrum scale bar */
    if (ry >= 3u && ry <= 8u) {
        for (u32 cx = 0u; cx < grad_w; cx++) {
            u8 y8 = (u8)((cx * 255u) / (grad_w - 1u));
            u32 sw = fc_luma8_to_fmt(y8, profile, 0xFFu, fmt);
            u32 sw_a = (sw >> 24u) & 0xFFu;
            u32 cell = sw;
            if (sw_a == 0u) {
                cell = (((cx >> 1u) + ry) & 1u) ? col_pass_b : col_pass_a;
            }
            out_row_352[pad_x + cx] = cell;
        }
    }

    /* Stop tick marks (rows 8..10) & numeric labels (rows 12..16):
     *   - EL Zone S-Log3 : -6 | -3 | -1 | 0 | +1 | +3 | +6 (exact S-Log3 EV stop positions!)
     *   - IRE False Color:  0 | 18 | 41 | 55 | 70 | 85 | 95+ */
    if (profile == FC_PROFILE_EL_ZONE) {
        static const u8 EL_STOP_Y8[7]  = { 14u, 43u, 75u, 105u, 133u, 171u, 234u };
        static const u8 EL_SIGN_G[7]   = { FC_GLYPH_MINUS, FC_GLYPH_MINUS, FC_GLYPH_MINUS, 255u,
                                           FC_GLYPH_PLUS,  FC_GLYPH_PLUS,  FC_GLYPH_PLUS };
        static const u8 EL_DIGIT_G[7]  = { 6u, 3u, 1u, 0u, 1u, 3u, 6u };
        if (ry >= 8u && ry <= 10u) {
            for (u32 i = 0u; i < 7u; i++) {
                u32 tx = pad_x + ((u32)EL_STOP_Y8[i] * (grad_w - 1u)) / 255u;
                if (tx < bar_w - 1u) out_row_352[tx] = col_white;
            }
        } else if (ry >= 12u && ry <= 16u) {
            u32 gr = ry - 12u;
            for (u32 i = 0u; i < 7u; i++) {
                u32 tx = pad_x + ((u32)EL_STOP_Y8[i] * (grad_w - 1u)) / 255u;
                if (EL_SIGN_G[i] == 255u) {
                    u32 lx = (tx > (glyph_w >> 1u)) ? (tx - (glyph_w >> 1u)) : 2u;
                    fc_draw_glyph_row_3x5(out_row_352, bar_w, lx, gr, EL_DIGIT_G[i], x_scale, col_white);
                } else {
                    u32 tot = 2u * glyph_w + gap_w;
                    u32 max_lx = bar_w - 2u - tot;
                    u32 lx = (tx > (tot >> 1u)) ? (tx - (tot >> 1u)) : 2u;
                    if (lx > max_lx) lx = max_lx;
                    fc_draw_glyph_row_3x5(out_row_352, bar_w, lx, gr, EL_SIGN_G[i], x_scale, col_white);
                    fc_draw_glyph_row_3x5(out_row_352, bar_w, lx + glyph_w + gap_w, gr, EL_DIGIT_G[i], x_scale, col_white);
                }
            }
        }
        return;
    }

    static const u8 STOP_IRE[7] = { 0u, 18u, 41u, 55u, 70u, 85u, 95u };
    if (ry >= 8u && ry <= 10u) {
        for (u32 i = 0u; i < 7u; i++) {
            u32 tx = pad_x + ((u32)STOP_IRE[i] * (grad_w - 1u)) / 100u;
            if (tx < bar_w - 1u) out_row_352[tx] = col_white;
        }
    } else if (ry >= 12u && ry <= 16u) {
        u32 gr = ry - 12u;
        for (u32 i = 0u; i < 7u; i++) {
            u32 ire = (u32)STOP_IRE[i];
            u32 tx  = pad_x + (ire * (grad_w - 1u)) / 100u;
            if (ire < 10u) {
                fc_draw_glyph_row_3x5(out_row_352, bar_w, tx, gr, ire, x_scale, col_white);
            } else if (i < 6u) {
                u32 tot = 2u * glyph_w + gap_w;
                u32 lx  = (tx > (tot >> 1u)) ? (tx - (tot >> 1u)) : 2u;
                fc_draw_glyph_row_3x5(out_row_352, bar_w, lx, gr, ire / 10u, x_scale, col_white);
                fc_draw_glyph_row_3x5(out_row_352, bar_w, lx + glyph_w + gap_w, gr, ire % 10u, x_scale, col_white);
            } else {
                u32 tot = 3u * glyph_w + 2u * gap_w;
                u32 max_lx = bar_w - 2u - tot;
                u32 lx = (tx > (tot >> 1u)) ? (tx - (tot >> 1u)) : 2u;
                if (lx > max_lx) lx = max_lx;
                fc_draw_glyph_row_3x5(out_row_352, bar_w, lx, gr, 9u, x_scale, col_white);
                fc_draw_glyph_row_3x5(out_row_352, bar_w, lx + glyph_w + gap_w, gr, 5u, x_scale, col_white);
                fc_draw_glyph_row_3x5(out_row_352, bar_w, lx + 2u * (glyph_w + gap_w), gr, 10u, x_scale, col_white);
            }
        }
    }
}

void fc_stamp_ire_legend_bar(
    u32 *out_px, u32 dst_w, u32 dst_h, fc_profile_t profile, wf_pixfmt_t fmt)
{
    if (!out_px || dst_w < 256u || dst_h < 64u) return;

    const u32 x_scale = (dst_w >= 480u) ? 2u : 1u;
    const u32 bar_w   = (dst_w >= 480u) ? 356u : 220u;
    const u32 bar_h   = 15u;
    const u32 pad_x   = 8u;
    const u32 grad_w  = bar_w - 2u * pad_x;
    const u32 x0      = (dst_w - bar_w) >> 1u;
    const u32 y0      = dst_h - bar_h - 2u;

    const u32 col_bg     = pack_rgba(0x0Au, 0x0Cu, 0x10u, 0xEEu, fmt);
    const u32 col_border = pack_rgba(0x88u, 0x92u, 0xA0u, 0xF0u, fmt);
    const u32 col_white  = pack_rgba(0xFFu, 0xFFu, 0xFFu, 0xFFu, fmt);
    const u32 col_pass_a = pack_rgba(0x22u, 0x26u, 0x2Eu, 0xE8u, fmt);
    const u32 col_pass_b = pack_rgba(0x36u, 0x3Cu, 0x46u, 0xE8u, fmt);

    /* 1. Draw dark obsidian pill container + 1px border */
    for (u32 ry = 0u; ry < bar_h; ry++) {
        u32 *row = out_px + (y0 + ry) * dst_w + x0;
        u32 is_tb = (ry == 0u || ry == bar_h - 1u);
        for (u32 rx = 0u; rx < bar_w; rx++) {
            row[rx] = (is_tb || rx == 0u || rx == bar_w - 1u) ? col_border : col_bg;
        }
    }

    /* 2. Draw 0..100% IRE False Color scale bar (rows y0+2 .. y0+6) */
    for (u32 cx = 0u; cx < grad_w; cx++) {
        u8 y8 = (u8)((cx * 255u) / (grad_w - 1u));
        u32 sw = fc_luma8_to_fmt(y8, profile, 0xF0u, fmt);
        u32 sw_a = (sw >> 24u) & 0xFFu;
        for (u32 ry = 2u; ry <= 6u; ry++) {
            u32 cell = sw;
            if (sw_a == 0u) {
                /* Transparent live-video pass-through zone: show dark subtle checker in legend */
                cell = (((cx >> 1u) + ry) & 1u) ? col_pass_b : col_pass_a;
            }
            out_px[(y0 + ry) * dst_w + x0 + pad_x + cx] = cell;
        }
    }

    /* 3. Stamp crisp 1px white IRE stop ticks & numeric labels: 0 | 18 | 41 | 55 | 70 | 85 | 95+ */
    static const u8 STOP_IRE[7] = { 0u, 18u, 41u, 55u, 70u, 85u, 95u };
    const u32 glyph_w = 3u * x_scale;
    const u32 gap_w   = x_scale;

    for (u32 i = 0u; i < 7u; i++) {
        u32 ire = (u32)STOP_IRE[i];
        u32 tx  = x0 + pad_x + (ire * (grad_w - 1u)) / 100u;
        /* 2-row tick notch directly below color bar */
        out_px[(y0 + 6u) * dst_w + tx] = col_white;
        out_px[(y0 + 7u) * dst_w + tx] = col_white;

        u32 gy = y0 + 9u;
        if (ire < 10u) {
            fc_draw_glyph_3x5(out_px, dst_w, dst_h, tx, gy, ire, x_scale, col_white);
        } else if (i < 6u) {
            u32 tot = 2u * glyph_w + gap_w;
            u32 lx  = (tx > (tot >> 1u)) ? (tx - (tot >> 1u)) : (x0 + 2u);
            fc_draw_glyph_3x5(out_px, dst_w, dst_h, lx, gy, ire / 10u, x_scale, col_white);
            fc_draw_glyph_3x5(out_px, dst_w, dst_h, lx + glyph_w + gap_w, gy, ire % 10u, x_scale, col_white);
        } else {
            /* "95+" clip marker right-aligned inside pill */
            u32 tot = 3u * glyph_w + 2u * gap_w;
            u32 max_lx = x0 + bar_w - 2u - tot;
            u32 lx = (tx > (tot >> 1u)) ? (tx - (tot >> 1u)) : (x0 + 2u);
            if (lx > max_lx) lx = max_lx;
            fc_draw_glyph_3x5(out_px, dst_w, dst_h, lx, gy, 9u, x_scale, col_white);
            fc_draw_glyph_3x5(out_px, dst_w, dst_h, lx + glyph_w + gap_w, gy, 5u, x_scale, col_white);
            fc_draw_glyph_3x5(out_px, dst_w, dst_h, lx + 2u * (glyph_w + gap_w), gy, 10u /* '+' */, x_scale, col_white);
        }
    }
}

/* ========================================================================
 * Wave 5 Planar Luma (8-bit / 10-bit) & MLUT_FCD Renderers (100% Preserved)
 * ======================================================================== */

void wf_render_luma8_to_fmt(
    const u8 *y_plane, u32 src_w, u32 src_h, u32 src_stride,
    wf_range_t range, u32 slog3_guides, wf_pixfmt_t fmt,
    u8 *density_256x128, u32 *out_256x128)
{
    if (!y_plane || !density_256x128 || !out_256x128 || src_w == 0u || src_h == 0u || src_stride < src_w) {
        return;
    }

    for (u32 i = 0u; i < WF_W * WF_H; i++) {
        density_256x128[i] = 0u;
    }

    u32 y_step = (src_h > 128u) ? (src_h / 128u) : 1u;
    u32 x_step = (src_w > 640u) ? (src_w / 512u) : 1u;

    for (u32 sy = 0u; sy < src_h; sy += y_step) {
        const u8 *row = y_plane + sy * src_stride;
        for (u32 sx = 0u; sx < src_w; sx += x_step) {
            u32 wx = (sx * WF_W) / src_w;
            if (wx >= WF_W) wx = WF_W - 1u;
            u32 ire10 = y8_to_ire10(row[sx], range);
            u32 wy = (WF_H - 1u) - ((ire10 * (WF_H - 1u) + 500u) / 1000u);
            u32 idx = wy * WF_W + wx;
            u8 c = density_256x128[idx];
            if (c < 255u) density_256x128[idx] = (u8)(c + 1u);
        }
    }

    wf_shade_density_buffer(density_256x128, slog3_guides, fmt, out_256x128);
}

void wf_render_luma10_to_fmt(
    const u16 *y_plane, u32 src_w, u32 src_h, u32 src_stride_px,
    wf_range_t range, u32 slog3_guides, wf_pixfmt_t fmt,
    u8 *density_256x128, u32 *out_256x128)
{
    if (!y_plane || !density_256x128 || !out_256x128 || src_w == 0u || src_h == 0u || src_stride_px < src_w) {
        return;
    }

    for (u32 i = 0u; i < WF_W * WF_H; i++) {
        density_256x128[i] = 0u;
    }

    u32 y_step = (src_h > 128u) ? (src_h / 128u) : 1u;
    u32 x_step = (src_w > 640u) ? (src_w / 512u) : 1u;

    for (u32 sy = 0u; sy < src_h; sy += y_step) {
        const u16 *row = y_plane + sy * src_stride_px;
        for (u32 sx = 0u; sx < src_w; sx += x_step) {
            u32 wx = (sx * WF_W) / src_w;
            if (wx >= WF_W) wx = WF_W - 1u;
            u32 ire10 = y10_to_ire10(row[sx], range);
            u32 wy = (WF_H - 1u) - ((ire10 * (WF_H - 1u) + 500u) / 1000u);
            u32 idx = wy * WF_W + wx;
            u8 c = density_256x128[idx];
            if (c < 255u) density_256x128[idx] = (u8)(c + 1u);
        }
    }

    wf_shade_density_buffer(density_256x128, slog3_guides, fmt, out_256x128);
}

void wf_render_histogram_luma8_to_fmt(
    const u8 *y_plane, u32 src_w, u32 src_h, u32 src_stride,
    wf_range_t range, u32 slog3_guides, wf_pixfmt_t fmt,
    u32 *bins_256, u32 *out_256x128)
{
    if (!y_plane || !bins_256 || !out_256x128 || src_w == 0u || src_h == 0u || src_stride < src_w) {
        return;
    }
    for (u32 i = 0u; i < WF_W; i++) bins_256[i] = 0u;

    u32 y_step = (src_h > 128u) ? (src_h / 128u) : 1u;
    u32 x_step = (src_w > 640u) ? (src_w / 512u) : 1u;

    for (u32 sy = 0u; sy < src_h; sy += y_step) {
        const u8 *row = y_plane + sy * src_stride;
        for (u32 sx = 0u; sx < src_w; sx += x_step) {
            u32 ire10 = y8_to_ire10(row[sx], range);
            u32 bin = (ire10 * 255u + 500u) / 1000u;
            if (bin > 255u) bin = 255u;
            bins_256[bin]++;
        }
    }
    wf_shade_histogram_bins(bins_256, slog3_guides, fmt, out_256x128);
}

void wf_render_histogram_luma10_to_fmt(
    const u16 *y_plane, u32 src_w, u32 src_h, u32 src_stride_px,
    wf_range_t range, u32 slog3_guides, wf_pixfmt_t fmt,
    u32 *bins_256, u32 *out_256x128)
{
    if (!y_plane || !bins_256 || !out_256x128 || src_w == 0u || src_h == 0u || src_stride_px < src_w) {
        return;
    }
    for (u32 i = 0u; i < WF_W; i++) bins_256[i] = 0u;

    u32 y_step = (src_h > 128u) ? (src_h / 128u) : 1u;
    u32 x_step = (src_w > 640u) ? (src_w / 512u) : 1u;

    for (u32 sy = 0u; sy < src_h; sy += y_step) {
        const u16 *row = y_plane + sy * src_stride_px;
        for (u32 sx = 0u; sx < src_w; sx += x_step) {
            u32 ire10 = y10_to_ire10(row[sx], range);
            u32 bin = (ire10 * 255u + 500u) / 1000u;
            if (bin > 255u) bin = 255u;
            bins_256[bin]++;
        }
    }
    wf_shade_histogram_bins(bins_256, slog3_guides, fmt, out_256x128);
}

void wf_render_luma8_to_argb8888(
    const u8 *y_plane, u32 src_w, u32 src_h, u32 src_stride,
    wf_range_t range, u32 slog3_guides,
    u8 *density_256x128, u32 *out_argb_256x128)
{
    wf_render_luma8_to_fmt(
        y_plane, src_w, src_h, src_stride, range, slog3_guides,
        WF_PIXFMT_ARGB8888, density_256x128, out_argb_256x128);
}

void fc_build_mlut_fcd_regs(fc_profile_t profile, mlut_fcd_regs_t *out) {
    if (!out) return;
    out->band_mask  = 0x000001FFu;
    out->master_en  = 1u;
    out->luma_kr_kg = 0x05b901b3u;
    out->luma_kb    = 0x00000094u;

    if (profile == FC_PROFILE_CINE_KEY || profile == FC_PROFILE_IRE_SPECTRUM ||
        profile == FC_PROFILE_EL_ZONE  || profile == FC_PROFILE_ASTRO_RED) {
        out->bands[0] = pack_band(  0u,  40u); /* <4% Purple Black Clip */
        out->bands[1] = pack_band( 40u, 100u); /* 4-10% Royal Blue Toe */
        out->bands[2] = pack_band(100u, 200u); /* 10-20% Cyan Dark Shadow */
        out->bands[3] = pack_band(200u, 380u); /* 20-38% Lower Midtone */
        out->bands[4] = pack_band(380u, 440u); /* 38-44% Emerald 18% Middle Grey (41% S-Log3) */
        out->bands[5] = pack_band(510u, 570u); /* 51-57% Pink +1 EV Skin Key */
        out->bands[6] = pack_band(780u, 870u); /* 78-87% Yellow Highlight Shoulder */
        out->bands[7] = pack_band(870u, 940u); /* 87-94% Orange Pre-Clip Warning */
        out->bands[8] = pack_band(940u, 1000u);/* >=94% Red White Clip */
    } else if (profile == FC_PROFILE_SLOG3_STOPS) {
        out->bands[0] = pack_band(  0u, 100u);
        out->bands[1] = pack_band(100u, 200u);
        out->bands[2] = pack_band(200u, 300u);
        out->bands[3] = pack_band(300u, 380u);
        out->bands[4] = pack_band(380u, 440u);
        out->bands[5] = pack_band(490u, 550u);
        out->bands[6] = pack_band(580u, 650u);
        out->bands[7] = pack_band(820u, 920u);
        out->bands[8] = pack_band(920u, 1000u);
    } else {
        out->bands[0] = pack_band(  0u,  25u);
        out->bands[1] = pack_band( 25u, 100u);
        out->bands[2] = pack_band(100u, 200u);
        out->bands[3] = pack_band(200u, 380u);
        out->bands[4] = pack_band(380u, 420u);
        out->bands[5] = pack_band(520u, 560u);
        out->bands[6] = pack_band(650u, 720u);
        out->bands[7] = pack_band(900u, 970u);
        out->bands[8] = pack_band(970u, 1000u);
    }
}

u32 fc_luma8_to_fmt(u8 y8, fc_profile_t profile, u8 alpha, wf_pixfmt_t fmt) {
    u32 ire10 = y8_to_ire10(y8, WF_RANGE_FULL);
    u32 r, g, b;
    u32 a_out = (u32)alpha;

    if (profile == FC_PROFILE_EL_ZONE) {
        /* Exact Sony S-Log3 15-Stop EL Zone Exposure Scale (18% Middle Gray = 420/1023 -> y8 = 105):
         *   -6 EV (<26) .. -1 EV (66..84) : Magenta -> Deep Purple -> Royal Blue -> Blue -> Cyan -> Teal
         *   -0.5 EV (85..95)              : Dark Neutral Gray
         *    0 EV (96..114, 18% Gray)     : Signature EL Zone Emerald Green (#22DC44)
         *   +0.5 EV (115..123)            : Light Neutral Gray
         *   +1 EV .. +5 EV (124..218)     : Warm Yellow -> Amber -> Signal Red -> Hot Pink -> Pale Pink
         *   +6 EV (>=219, Clip)           : Pure White (#FFFFFF) */
        if      (y8 <  26u) { r = 0x50u; g = 0x00u; b = 0x70u; } /* -6 EV: Deep Magenta (noise floor) */
        else if (y8 <  30u) { r = 0x38u; g = 0x14u; b = 0x8Cu; } /* -5 EV: Dark Purple */
        else if (y8 <  37u) { r = 0x00u; g = 0x38u; b = 0xD8u; } /* -4 EV: Royal Blue */
        else if (y8 <  49u) { r = 0x00u; g = 0x78u; b = 0xF0u; } /* -3 EV: Medium Blue */
        else if (y8 <  66u) { r = 0x00u; g = 0xC8u; b = 0xE8u; } /* -2 EV: Cyan */
        else if (y8 <  85u) { r = 0x58u; g = 0xE0u; b = 0xD8u; } /* -1 EV: Cool Teal */
        else if (y8 <  96u) { r = 0x50u; g = 0x56u; b = 0x5Eu; } /* -0.5 EV: Dark Gray */
        else if (y8 <= 114u){ r = 0x22u; g = 0xDCu; b = 0x44u; } /*  0 EV: 18% Middle Gray (41% IRE) */
        else if (y8 <= 123u){ r = 0x98u; g = 0xA0u; b = 0xAAu; } /* +0.5 EV: Light Gray */
        else if (y8 <= 142u){ r = 0xF8u; g = 0xE8u; b = 0x28u; } /* +1 EV: Warm Yellow (Skin Key) */
        else if (y8 <= 161u){ r = 0xFFu; g = 0x94u; b = 0x18u; } /* +2 EV: Amber Orange */
        else if (y8 <= 180u){ r = 0xF0u; g = 0x24u; b = 0x20u; } /* +3 EV: Signal Red */
        else if (y8 <= 199u){ r = 0xFFu; g = 0x50u; b = 0xA8u; } /* +4 EV: Hot Pink */
        else if (y8 <= 218u){ r = 0xFFu; g = 0xA8u; b = 0xD8u; } /* +5 EV: Pale Pink */
        else                { r = 0xFFu; g = 0xFFu; b = 0xFFu; } /* +6 EV: Pure White Clip */
    } else if (profile == FC_PROFILE_ASTRO_RED) {
        /* 650 nm Scotopic Dark-Adaptation Preservation (Astrophotography / Concert / Night):
         *   - 100% opaque crimson (G=0, B=0, alpha>=0xF0 -> 4-bit 0xF blocks ALL blue/green live-view photons!)
         *   - Smooth monotonic +1.5 EV shadow lift reveals faint stars/horizon while capping highlights at 240. */
        u32 y = (u32)y8;
        if      (y <  16u) r = 12u  + y * 3u;
        else if (y <  64u) r = 60u  + ((y - 16u)  * 84u) / 48u;
        else if (y < 160u) r = 144u + ((y - 64u)  * 64u) / 96u;
        else               r = 208u + ((y - 160u) * 32u) / 95u;
        if (r > 240u) r = 240u;
        g = 0u;
        b = 0u;
        if (a_out < 0xF0u) a_out = 0xF0u;
    } else if (profile == FC_PROFILE_CINE_KEY || profile == FC_PROFILE_IRE_SPECTRUM) {
        /* Reference ARRI / Sony CineAlta / Atomos IRE Scale:
         *   - CINE_KEY     : unremarkable neutral midtones (20-38%, 44-51%, 57-78%) are 100% TRANSPARENT
         *                    (alpha = 0 -> zero greyscale ghosting, crystal-clear 60 fps live video!)
         *   - IRE_SPECTRUM : quantized stepped perceptual contour bands across full 0..100% IRE */
        u32 is_key = (profile == FC_PROFILE_CINE_KEY) ? 1u : 0u;
        if      (ire10 <  40u) { r = 0x7Cu; g = 0x00u; b = 0xB8u; } /* < 4%  : Deep Violet Black Clip */
        else if (ire10 < 100u) { r = 0x00u; g = 0x44u; b = 0xEEu; } /* 4-10% : Royal Blue Deep Toe */
        else if (ire10 < 200u) { r = 0x00u; g = 0xBCu; b = 0xE6u; } /* 10-20%: Cyan / Teal Dark Shadow */
        else if (ire10 < 380u) {
            if (is_key) return 0u;
            if (ire10 < 290u)  { r = 0x34u; g = 0x3Au; b = 0x46u; } /* 20-29%: Stepped Dark Slate */
            else               { r = 0x54u; g = 0x5Cu; b = 0x6Au; } /* 29-38%: Stepped Mid Slate */
        }
        else if (ire10 <= 440u){ r = 0x22u; g = 0xD4u; b = 0x55u; } /* 38-44%: Emerald 18% Middle Grey (41%) */
        else if (ire10 < 510u) {
            if (is_key) return 0u;
            r = 0x78u; g = 0x80u; b = 0x8Eu;                         /* 44-51%: Stepped Neutral Grey */
        }
        else if (ire10 <= 570u){ r = 0xFFu; g = 0x6Eu; b = 0xB4u; } /* 51-57%: Salmon Pink +1 EV Skin Key */
        else if (ire10 < 780u) {
            if (is_key) return 0u;
            if (ire10 < 680u)  { r = 0x9Eu; g = 0xA6u; b = 0xB2u; } /* 57-68%: Stepped Silver Grey */
            else               { r = 0xC6u; g = 0xCCu; b = 0xD6u; } /* 68-78%: Stepped Bright Silver */
        }
        else if (ire10 < 870u) { r = 0xFFu; g = 0xE0u; b = 0x20u; } /* 78-87%: Warm Yellow Shoulder */
        else if (ire10 < 940u) { r = 0xFFu; g = 0x88u; b = 0x11u; } /* 87-94%: Bright Orange Pre-Clip */
        else                   { r = 0xF4u; g = 0x18u; b = 0x18u; } /* >= 94%: Signal Red White Clip */
    } else if (profile == FC_PROFILE_SLOG3_STOPS) {
        if      (ire10 < 100u) { r = 0x5Bu; g = 0x00u; b = 0x80u; }
        else if (ire10 < 200u) { r = 0x00u; g = 0x28u; b = 0xC8u; }
        else if (ire10 < 300u) { r = 0x00u; g = 0xA8u; b = 0xE8u; }
        else if (ire10 < 380u) { r = y8;    g = y8;    b = y8;    }
        else if (ire10 <= 440u){ r = 0x22u; g = 0xC5u; b = 0x5Eu; }
        else if (ire10 < 490u) { r = y8;    g = y8;    b = y8;    }
        else if (ire10 <= 550u){ r = 0xF4u; g = 0x72u; b = 0xB6u; }
        else if (ire10 < 820u) { r = y8;    g = y8;    b = y8;    }
        else if (ire10 < 920u) { r = 0xFAu; g = 0xCCu; b = 0x15u; }
        else                   { r = 0xEFu; g = 0x20u; b = 0x20u; }
    } else {
        if      (ire10 <  25u) { r = 0x6Bu; g = 0x00u; b = 0x99u; }
        else if (ire10 < 100u) { r = 0x00u; g = 0x33u; b = 0xDDu; }
        else if (ire10 < 200u) { r = 0x00u; g = 0xB8u; b = 0xE6u; }
        else if (ire10 < 380u) { r = y8;    g = y8;    b = y8;    }
        else if (ire10 <= 420u){ r = 0x22u; g = 0xC5u; b = 0x5Eu; }
        else if (ire10 < 520u) { r = y8;    g = y8;    b = y8;    }
        else if (ire10 <= 560u){ r = 0xF4u; g = 0x72u; b = 0xB6u; }
        else if (ire10 < 900u) { r = y8;    g = y8;    b = y8;    }
        else if (ire10 < 970u) { r = 0xFAu; g = 0xCCu; b = 0x15u; }
        else                   { r = 0xEFu; g = 0x20u; b = 0x20u; }
    }
    return pack_rgba(r, g, b, a_out, fmt);
}

u32 fc_luma8_to_argb8888(u8 y8, fc_profile_t profile, u8 alpha) {
    return fc_luma8_to_fmt(y8, profile, alpha, WF_PIXFMT_ARGB8888);
}

void fc_render_luma8_to_fmt(
    const u8 *y_plane, u32 src_w, u32 src_h, u32 src_stride,
    u32 dst_w, u32 dst_h, fc_profile_t profile, u8 alpha, wf_pixfmt_t fmt,
    u32 *out_px)
{
    if (!y_plane || !out_px || src_w == 0u || src_h == 0u || src_stride < src_w || dst_w == 0u || dst_h == 0u) {
        return;
    }
    for (u32 dy = 0u; dy < dst_h; dy++) {
        u32 sy = (dy * src_h) / dst_h;
        const u8 *row = y_plane + sy * src_stride;
        u32 *dst = out_px + dy * dst_w;
        for (u32 dx = 0u; dx < dst_w; dx++) {
            u32 sx = (dx * src_w) / dst_w;
            dst[dx] = fc_luma8_to_fmt(row[sx], profile, alpha, fmt);
        }
    }
}

void fc_render_luma8_to_argb8888(
    const u8 *y_plane, u32 src_w, u32 src_h, u32 src_stride,
    u32 dst_w, u32 dst_h, fc_profile_t profile, u8 alpha,
    u32 *out_argb)
{
    fc_render_luma8_to_fmt(
        y_plane, src_w, src_h, src_stride, dst_w, dst_h,
        profile, alpha, WF_PIXFMT_ARGB8888, out_argb);
}

/* ========================================================================
 * Wave 15: Live RGB Parade (3x84 px) & RED/ARRI Exposure Traffic-Light Meter
 * ======================================================================== */

/* Exact integer BT.709 UYVY macropixel [Cb, Y0, Cr, Y1] -> RGB pair.
 * Splits 403 = 256 + 147 and 475 = 256 + 219 so AArch64 NEON int16x8_t stays 100% overflow-free
 * and matches this scalar path bit-for-bit across all 2^24 (Cb, Y, Cr) combinations (<= 1 LSB vs float). */
void wf_uyvy8_to_rgb_pair(
    u8 cb_u, u8 y0_u, u8 cr_u, u8 y1_u,
    u8 *r0, u8 *g0, u8 *b0, u8 *r1, u8 *g1, u8 *b1)
{
    int cb = (int)cb_u - 128;
    int cr = (int)cr_u - 128;
    int dR = cr + ((147 * cr + 128) >> 8);
    int dG = ((-48 * cb - 120 * cr) + 128) >> 8;
    int dB = cb + ((219 * cb + 128) >> 8);

    int y0 = (int)y0_u;
    int y1 = (int)y1_u;
    *r0 = (u8)clamp_u8_i(y0 + dR);
    *g0 = (u8)clamp_u8_i(y0 + dG);
    *b0 = (u8)clamp_u8_i(y0 + dB);
    *r1 = (u8)clamp_u8_i(y1 + dR);
    *g1 = (u8)clamp_u8_i(y1 + dG);
    *b1 = (u8)clamp_u8_i(y1 + dB);
}

static u8 wf_traffic_stage(u32 count, u32 total) {
    if (total == 0u || count == 0u) return 0u;
    u64 num = (u64)count * 1000ULL;
    u64 den = (u64)total;
    if (num < den)        return 0u; /* < 0.1% */
    if (num < den * 10ULL) return 1u; /* 0.1% .. <1.0% (Caution) */
    if (num < den * 30ULL) return 2u; /* 1.0% .. <3.0% (Active Clip) */
    return 3u;                        /* >= 3.0% (Severe Alert) */
}

static void wf_finalize_traffic_stats(wf_traffic_stats_t *st) {
    if (!st) return;
    if (st->total_px == 0u) {
        st->hi_pct_x10 = 0u;
        st->lo_pct_x10 = 0u;
        st->stage_r = 0u;
        st->stage_g = 0u;
        st->stage_b = 0u;
        st->stage_s = 0u;
        return;
    }
    u32 hi_x10 = (u32)(((u64)st->clip_any * 1000ULL) / (u64)st->total_px);
    u32 lo_x10 = (u32)(((u64)st->crush_s  * 1000ULL) / (u64)st->total_px);
    if (hi_x10 == 0u && st->clip_any > 0u && (u64)st->clip_any * 2000ULL >= (u64)st->total_px) {
        hi_x10 = 1u;
    }
    if (hi_x10 > 999u) hi_x10 = 999u;
    if (lo_x10 > 999u) lo_x10 = 999u;
    st->hi_pct_x10 = hi_x10;
    st->lo_pct_x10 = lo_x10;
    st->stage_r    = wf_traffic_stage(st->clip_r,  st->total_px);
    st->stage_g    = wf_traffic_stage(st->clip_g,  st->total_px);
    st->stage_b    = wf_traffic_stage(st->clip_b,  st->total_px);
    st->stage_s    = wf_traffic_stage(st->crush_s, st->total_px);
}

#ifdef __ARM_NEON
/* Convert 16 packed UYVY macropixels (64 B = 32 pixels) into 8-bit RGB using overflow-free Q8 BT.709 NEON. */
static inline void wf_neon_uyvy16_to_rgb(
    const u8 *src64,
    uint8x16_t *out_r0, uint8x16_t *out_g0, uint8x16_t *out_b0,
    uint8x16_t *out_r1, uint8x16_t *out_g1, uint8x16_t *out_b1,
    uint8x16_t *out_y0, uint8x16_t *out_y1)
{
    uint8x16x4_t u = vld4q_u8(src64); /* val[0]=Cb, val[1]=Y0, val[2]=Cr, val[3]=Y1 */
    const int16x8_t v128 = vdupq_n_s16(128);

    int16x8_t cb_lo = vsubq_s16(vreinterpretq_s16_u16(vmovl_u8(vget_low_u8(u.val[0]))),  v128);
    int16x8_t cb_hi = vsubq_s16(vreinterpretq_s16_u16(vmovl_u8(vget_high_u8(u.val[0]))), v128);
    int16x8_t cr_lo = vsubq_s16(vreinterpretq_s16_u16(vmovl_u8(vget_low_u8(u.val[2]))),  v128);
    int16x8_t cr_hi = vsubq_s16(vreinterpretq_s16_u16(vmovl_u8(vget_high_u8(u.val[2]))), v128);

    int16x8_t dR_lo = vaddq_s16(cr_lo, vrshrq_n_s16(vmulq_n_s16(cr_lo, 147), 8));
    int16x8_t dR_hi = vaddq_s16(cr_hi, vrshrq_n_s16(vmulq_n_s16(cr_hi, 147), 8));
    int16x8_t dG_lo = vrshrq_n_s16(vmlaq_n_s16(vmulq_n_s16(cb_lo, -48), cr_lo, -120), 8);
    int16x8_t dG_hi = vrshrq_n_s16(vmlaq_n_s16(vmulq_n_s16(cb_hi, -48), cr_hi, -120), 8);
    int16x8_t dB_lo = vaddq_s16(cb_lo, vrshrq_n_s16(vmulq_n_s16(cb_lo, 219), 8));
    int16x8_t dB_hi = vaddq_s16(cb_hi, vrshrq_n_s16(vmulq_n_s16(cb_hi, 219), 8));

    int16x8_t y0_lo = vreinterpretq_s16_u16(vmovl_u8(vget_low_u8(u.val[1])));
    int16x8_t y0_hi = vreinterpretq_s16_u16(vmovl_u8(vget_high_u8(u.val[1])));
    int16x8_t y1_lo = vreinterpretq_s16_u16(vmovl_u8(vget_low_u8(u.val[3])));
    int16x8_t y1_hi = vreinterpretq_s16_u16(vmovl_u8(vget_high_u8(u.val[3])));

    *out_r0 = vcombine_u8(vqmovun_s16(vaddq_s16(y0_lo, dR_lo)), vqmovun_s16(vaddq_s16(y0_hi, dR_hi)));
    *out_g0 = vcombine_u8(vqmovun_s16(vaddq_s16(y0_lo, dG_lo)), vqmovun_s16(vaddq_s16(y0_hi, dG_hi)));
    *out_b0 = vcombine_u8(vqmovun_s16(vaddq_s16(y0_lo, dB_lo)), vqmovun_s16(vaddq_s16(y0_hi, dB_hi)));
    *out_r1 = vcombine_u8(vqmovun_s16(vaddq_s16(y1_lo, dR_lo)), vqmovun_s16(vaddq_s16(y1_hi, dR_hi)));
    *out_g1 = vcombine_u8(vqmovun_s16(vaddq_s16(y1_lo, dG_lo)), vqmovun_s16(vaddq_s16(y1_hi, dG_hi)));
    *out_b1 = vcombine_u8(vqmovun_s16(vaddq_s16(y1_lo, dB_lo)), vqmovun_s16(vaddq_s16(y1_hi, dB_hi)));
    *out_y0 = u.val[1];
    *out_y1 = u.val[3];
}

static inline u32 wf_neon_count_mask_u8(uint8x16_t m) {
    /* m lanes are 0xFF (matched) or 0x00 -> vshrq_n_u8(m, 7) gives 1 or 0; vaddlvq_u8 sums to 0..16! */
    return (u32)vaddlvq_u8(vshrq_n_u8(m, 7));
}
#endif

void wf_compute_traffic_light_uyvy8(
    const u8 *uyvy_rows, u32 src_w, u32 num_rows, u32 row_stride_bytes,
    wf_traffic_stats_t *out)
{
    if (!out) return;
    out->total_px = 0u;
    out->clip_r   = 0u;
    out->clip_g   = 0u;
    out->clip_b   = 0u;
    out->crush_s  = 0u;
    out->clip_any = 0u;
    if (!uyvy_rows || src_w < 2u || num_rows == 0u || row_stride_bytes < src_w * 2u) {
        wf_finalize_traffic_stats(out);
        return;
    }

    u32 mp_w   = src_w >> 1u;
    u32 y_step = (num_rows > 128u) ? (num_rows / 128u) : 1u;
    u32 tot = 0u, cr_n = 0u, cg_n = 0u, cb_n = 0u, cs_n = 0u, ca_n = 0u;

#ifdef __ARM_NEON
    const uint8x16_t v_hi = vdupq_n_u8(242u);
    const uint8x16_t v_lo = vdupq_n_u8(10u);
#endif

    for (u32 sy = 0u; sy < num_rows; sy += y_step) {
        const u8 *row = uyvy_rows + sy * row_stride_bytes;
        u32 mp = 0u;
#ifdef __ARM_NEON
        for (; mp + 16u <= mp_w; mp += 16u) {
            uint8x16_t r0, g0, b0, r1, g1, b1, y0, y1;
            wf_neon_uyvy16_to_rgb(row + mp * 4u, &r0, &g0, &b0, &r1, &g1, &b1, &y0, &y1);
            uint8x16_t mr0 = vcgeq_u8(r0, v_hi), mr1 = vcgeq_u8(r1, v_hi);
            uint8x16_t mg0 = vcgeq_u8(g0, v_hi), mg1 = vcgeq_u8(g1, v_hi);
            uint8x16_t mb0 = vcgeq_u8(b0, v_hi), mb1 = vcgeq_u8(b1, v_hi);
            uint8x16_t ma0 = vorrq_u8(vorrq_u8(mr0, mg0), mb0);
            uint8x16_t ma1 = vorrq_u8(vorrq_u8(mr1, mg1), mb1);
            uint8x16_t ms0 = vcleq_u8(y0, v_lo), ms1 = vcleq_u8(y1, v_lo);

            cr_n += wf_neon_count_mask_u8(mr0) + wf_neon_count_mask_u8(mr1);
            cg_n += wf_neon_count_mask_u8(mg0) + wf_neon_count_mask_u8(mg1);
            cb_n += wf_neon_count_mask_u8(mb0) + wf_neon_count_mask_u8(mb1);
            ca_n += wf_neon_count_mask_u8(ma0) + wf_neon_count_mask_u8(ma1);
            cs_n += wf_neon_count_mask_u8(ms0) + wf_neon_count_mask_u8(ms1);
            tot  += 32u;
        }
#endif
        for (; mp < mp_w; mp++) {
            u32 off = mp * 4u;
            u8 r0, g0, b0, r1, g1, b1;
            u8 y0 = row[off + 1u];
            u8 y1 = row[off + 3u];
            wf_uyvy8_to_rgb_pair(row[off + 0u], y0, row[off + 2u], y1,
                                 &r0, &g0, &b0, &r1, &g1, &b1);
            u32 h0r = (r0 >= 242u), h0g = (g0 >= 242u), h0b = (b0 >= 242u);
            u32 h1r = (r1 >= 242u), h1g = (g1 >= 242u), h1b = (b1 >= 242u);
            cr_n += h0r + h1r;
            cg_n += h0g + h1g;
            cb_n += h0b + h1b;
            ca_n += (h0r | h0g | h0b) + (h1r | h1g | h1b);
            cs_n += (u32)(y0 <= 10u) + (u32)(y1 <= 10u);
            tot  += 2u;
        }
    }

    out->total_px = tot;
    out->clip_r   = cr_n;
    out->clip_g   = cg_n;
    out->clip_b   = cb_n;
    out->crush_s  = cs_n;
    out->clip_any = ca_n;
    wf_finalize_traffic_stats(out);
}

static void wf_draw_tl_lamp(
    u32 *out, u32 stride, u32 lx, u32 ly, u32 stage,
    u32 ch_r, u32 ch_g, u32 ch_b, wf_pixfmt_t fmt)
{
    /* 10x10 rounded LED lamp (cut 4 corner pixels) with 4 RED/ARRI severity stages */
    u32 rim_col, fill_col, core_col;
    if (stage == 0u) {
        rim_col  = pack_rgba(0x3Cu + (ch_r >> 3u), 0x3Cu + (ch_g >> 3u), 0x42u + (ch_b >> 3u), 0xD8u, fmt);
        fill_col = pack_rgba(0x1Cu, 0x20u, 0x26u, 0xD0u, fmt);
        core_col = fill_col;
    } else if (stage == 1u) {
        rim_col  = pack_rgba(ch_r, ch_g, ch_b, 0xF0u, fmt);
        fill_col = pack_rgba((ch_r * 3u) >> 2u, (ch_g * 3u) >> 2u, (ch_b * 3u) >> 2u, 0xE8u, fmt);
        core_col = pack_rgba(ch_r, ch_g, ch_b, 0xF0u, fmt);
    } else if (stage == 2u) {
        rim_col  = pack_rgba((ch_r + 255u) >> 1u, (ch_g + 255u) >> 1u, (ch_b + 255u) >> 1u, 0xFFu, fmt);
        fill_col = pack_rgba(ch_r, ch_g, ch_b, 0xFFu, fmt);
        core_col = pack_rgba((ch_r + 255u) >> 1u, (ch_g + 255u) >> 1u, (ch_b + 255u) >> 1u, 0xFFu, fmt);
    } else {
        /* Stage 3 Severe Alert: crisp 1px white warning bezel + bright hot core */
        rim_col  = pack_rgba(0xFFu, 0xFFu, 0xFFu, 0xFFu, fmt);
        fill_col = pack_rgba(ch_r, ch_g, ch_b, 0xFFu, fmt);
        core_col = pack_rgba(0xFFu, 0xF4u, 0xE8u, 0xFFu, fmt);
    }

    for (u32 dy = 0u; dy < 10u; dy++) {
        for (u32 dx = 0u; dx < 10u; dx++) {
            /* Cut 4 outer corner pixels for crisp circular/pill LED look */
            if ((dx == 0u || dx == 9u) && (dy == 0u || dy == 9u)) continue;
            int is_rim = (dx == 0u || dx == 9u || dy == 0u || dy == 9u ||
                          ((dx == 1u || dx == 8u) && (dy == 1u || dy == 8u)));
            int is_core = (dx >= 3u && dx <= 6u && dy >= 3u && dy <= 6u);
            out[(ly + dy) * stride + (lx + dx)] = is_rim ? rim_col : (is_core ? core_col : fill_col);
        }
    }
}

static void wf_render_traffic_light_rect(
    const wf_traffic_stats_t *st, wf_pixfmt_t fmt,
    u32 *dst, u32 dst_stride, u32 dst_h, u32 x0, u32 y0)
{
    if (!st || !dst) return;
    u32 severe = (st->stage_r >= 3u || st->stage_g >= 3u || st->stage_b >= 3u) ? 1u : 0u;
    u32 col_bg     = pack_rgba(0x0Au, 0x0Cu, 0x10u, 0xD4u, fmt);
    u32 col_border = severe
                     ? pack_rgba(0xFFu, 0x38u, 0x38u, 0xFFu, fmt)
                     : pack_rgba(0x78u, 0x82u, 0x90u, 0xE4u, fmt);

    /* 1. Rounded obsidian pill (96x22) + 1px bezel */
    for (u32 dy = 0u; dy < TL_H; dy++) {
        u32 py = y0 + dy;
        if (py >= dst_h) break;
        u32 *row = dst + py * dst_stride + x0;
        for (u32 dx = 0u; dx < TL_W; dx++) {
            if ((dx == 0u || dx == TL_W - 1u) && (dy == 0u || dy == TL_H - 1u)) {
                row[dx] = 0u; /* transparent rounded corner */
                continue;
            }
            int is_edge = (dy == 0u || dy == TL_H - 1u || dx == 0u || dx == TL_W - 1u);
            row[dx] = is_edge ? col_border : col_bg;
        }
    }

    /* 2. RED-style Left Shadow Goalpost (x=2) & Right Highlight Goalpost (x=93), height 0..16 px */
    u32 lo_bar = (st->lo_pct_x10 >= 100u) ? 16u : ((st->lo_pct_x10 * 16u + 50u) / 100u);
    if (lo_bar == 0u && st->stage_s > 0u) lo_bar = 2u;
    u32 hi_bar = (st->hi_pct_x10 >= 100u) ? 16u : ((st->hi_pct_x10 * 16u + 50u) / 100u);
    if (hi_bar == 0u && (st->stage_r | st->stage_g | st->stage_b) > 0u) hi_bar = 2u;

    u32 col_gp_lo = (st->stage_s >= 2u) ? pack_rgba(0x28u, 0xD8u, 0xFFu, 0xFFu, fmt)
                                        : pack_rgba(0x38u, 0x88u, 0xB8u, 0xE0u, fmt);
    u32 col_gp_hi = severe              ? pack_rgba(0xFFu, 0x28u, 0x28u, 0xFFu, fmt)
                                        : pack_rgba(0xFFu, 0xA8u, 0x20u, 0xF0u, fmt);
    u32 col_gp_tr = pack_rgba(0x28u, 0x2Eu, 0x36u, 0xC0u, fmt);
    for (u32 k = 0u; k < 16u; k++) {
        u32 gy = y0 + 18u - k;
        dst[gy * dst_stride + x0 + 2u]           = (k < lo_bar) ? col_gp_lo : col_gp_tr;
        dst[gy * dst_stride + x0 + TL_W - 3u]    = (k < hi_bar) ? col_gp_hi : col_gp_tr;
    }

    /* 3. 3x5 Channel Headers ('R', 'G', 'B', 'S') at y=2..6 + 10x10 Rounded LEDs at y=9..18 */
    static const u8  CH_GLYPH[4] = { FC_GLYPH_R, FC_GLYPH_G, FC_GLYPH_B, FC_GLYPH_S };
    static const u8  CH_RGB[4][3] = {
        { 0xFFu, 0x30u, 0x30u }, /* R */
        { 0x28u, 0xEEu, 0x58u }, /* G */
        { 0x38u, 0x90u, 0xFFu }, /* B */
        { 0x28u, 0xDCu, 0xFFu }, /* S (Shadow crush) */
    };
    u8 stages[4] = { st->stage_r, st->stage_g, st->stage_b, st->stage_s };
    for (u32 c = 0u; c < 4u; c++) {
        u32 lx = x0 + 5u + c * 13u; /* lamps at x0+{5, 18, 31, 44}, end at x0+53 */
        u32 lcol = stages[c]
                   ? pack_rgba(CH_RGB[c][0], CH_RGB[c][1], CH_RGB[c][2], 0xFFu, fmt)
                   : pack_rgba(0x98u, 0xA0u, 0xACu, 0xE0u, fmt);
        fc_draw_glyph_3x5(dst, dst_stride, dst_h, lx + 3u, y0 + 2u, CH_GLYPH[c], 1u, lcol);
        wf_draw_tl_lamp(dst, dst_stride, lx, y0 + 9u, stages[c],
                        CH_RGB[c][0], CH_RGB[c][1], CH_RGB[c][2], fmt);
    }

    /* 4. Right-Side Highlight Clip Readout ("OK" / "0.4%" / "14%") at x=59..90, y=9..13 (x2 vertical? 1x crisp!) */
    u32 txt_col;
    if (st->hi_pct_x10 >= 20u) {
        txt_col = pack_rgba(0xFFu, 0x3Cu, 0x3Cu, 0xFFu, fmt); /* >= 2.0%: Red alert */
    } else if (st->hi_pct_x10 >= 1u) {
        txt_col = pack_rgba(0xFFu, 0xC8u, 0x38u, 0xFFu, fmt); /* 0.1..1.9%: Amber caution */
    } else {
        txt_col = pack_rgba(0x48u, 0xEEu, 0x78u, 0xFFu, fmt); /* 0.0%: Emerald OK */
    }

    u32 tx = x0 + 60u;
    u32 ty = y0 + 11u;
    if (st->hi_pct_x10 == 0u) {
        fc_draw_glyph_3x5(dst, dst_stride, dst_h, tx + 6u,  ty, FC_GLYPH_O, 1u, txt_col);
        fc_draw_glyph_3x5(dst, dst_stride, dst_h, tx + 10u, ty, FC_GLYPH_K, 1u, txt_col);
    } else if (st->hi_pct_x10 < 100u) {
        /* "X.Y%" -> 3+1 + 3+1 + 3+1 + 3 = 15 px, fits cleanly in x0+60..90! */
        u32 whole = st->hi_pct_x10 / 10u;
        u32 frac  = st->hi_pct_x10 % 10u;
        fc_draw_glyph_3x5(dst, dst_stride, dst_h, tx + 0u,  ty, whole,        1u, txt_col);
        fc_draw_glyph_3x5(dst, dst_stride, dst_h, tx + 4u,  ty, FC_GLYPH_DOT, 1u, txt_col);
        fc_draw_glyph_3x5(dst, dst_stride, dst_h, tx + 8u,  ty, frac,         1u, txt_col);
        fc_draw_glyph_3x5(dst, dst_stride, dst_h, tx + 12u, ty, FC_GLYPH_PCT, 1u, txt_col);
    } else {
        /* "XX%" (10%..99%) */
        u32 pct = st->hi_pct_x10 / 10u;
        if (pct > 99u) pct = 99u;
        fc_draw_glyph_3x5(dst, dst_stride, dst_h, tx + 2u,  ty, pct / 10u,    1u, txt_col);
        fc_draw_glyph_3x5(dst, dst_stride, dst_h, tx + 6u,  ty, pct % 10u,    1u, txt_col);
        fc_draw_glyph_3x5(dst, dst_stride, dst_h, tx + 10u, ty, FC_GLYPH_PCT, 1u, txt_col);
    }
}

void wf_render_traffic_light_to_fmt(
    const wf_traffic_stats_t *st, wf_pixfmt_t fmt, u32 *out_96x22)
{
    if (!st || !out_96x22) return;
    wf_render_traffic_light_rect(st, fmt, out_96x22, TL_W, TL_H, 0u, 0u);
}

void wf_stamp_docked_traffic_top(
    const wf_traffic_stats_t *st, wf_pixfmt_t fmt, u32 *out_256x152)
{
    if (!st || !out_256x152) return;
    u32 top_rows = TL_H + TL_GAP; /* 24 rows */
    for (u32 i = 0u; i < top_rows * WF_W; i++) {
        out_256x152[i] = 0u; /* 100% transparent left/gap area -> 0 bus traffic on blit! */
    }
    wf_render_traffic_light_rect(st, fmt, out_256x152, WF_W, WF_DOCKED_H, WF_W - TL_W, 0u);
}

void wf_render_uyvy8_rgb_parade_to_fmt(
    const u8 *uyvy_rows, u32 src_w, u32 num_rows, u32 row_stride_bytes,
    wf_range_t range, u32 slog3_guides, wf_pixfmt_t fmt,
    u8 *density_32k, u32 *out_256x128, wf_traffic_stats_t *out_stats)
{
    if (!uyvy_rows || !density_32k || !out_256x128 ||
        src_w < 2u || num_rows == 0u || row_stride_bytes < src_w * 2u) {
        if (out_stats) {
            out_stats->total_px = 0u;
            wf_finalize_traffic_stats(out_stats);
        }
        return;
    }

    const u32 lane_cells = PR_LANE_W * WF_H;       /* 84 * 128 = 10,752 B */
    const u32 tot_cells  = 3u * lane_cells;        /* 32,256 B <= 32,768 B */
    u8 *dens_r = density_32k;
    u8 *dens_g = density_32k + lane_cells;
    u8 *dens_b = density_32k + 2u * lane_cells;
    for (u32 i = 0u; i < tot_cells; i++) density_32k[i] = 0u;

    /* Precompute 256-entry value->row LUT & pair->column LUT (0 divisions in inner loop!) */
    u8 row_lut[256];
    for (u32 v = 0u; v < 256u; v++) {
        u32 ire10 = y8_to_ire10((u8)v, range);
        row_lut[v] = (u8)((WF_H - 1u) - ((ire10 * (WF_H - 1u) + 500u) / 1000u));
    }

    u32 mp_w = src_w >> 1u;
    u8 col_lut[1024];
    u32 lut_n = (mp_w <= 1024u) ? mp_w : 1024u;
    for (u32 mp = 0u; mp < lut_n; mp++) {
        u32 cx = (mp * PR_LANE_W) / mp_w;
        if (cx >= PR_LANE_W) cx = PR_LANE_W - 1u;
        col_lut[mp] = (u8)cx;
    }

    u32 y_step = (num_rows > 128u) ? (num_rows / 128u) : 1u;
    u32 tot = 0u, cr_n = 0u, cg_n = 0u, cb_n = 0u, cs_n = 0u, ca_n = 0u;

#ifdef __ARM_NEON
    const uint8x16_t v_hi = vdupq_n_u8(242u);
    const uint8x16_t v_lo = vdupq_n_u8(10u);
#endif

    for (u32 sy = 0u; sy < num_rows; sy += y_step) {
        const u8 *row = uyvy_rows + sy * row_stride_bytes;
        u32 mp = 0u;
#ifdef __ARM_NEON
        for (; mp + 16u <= mp_w; mp += 16u) {
            uint8x16_t vr0, vg0, vb0, vr1, vg1, vb1, vy0, vy1;
            wf_neon_uyvy16_to_rgb(row + mp * 4u, &vr0, &vg0, &vb0, &vr1, &vg1, &vb1, &vy0, &vy1);

            if (out_stats) {
                uint8x16_t mr0 = vcgeq_u8(vr0, v_hi), mr1 = vcgeq_u8(vr1, v_hi);
                uint8x16_t mg0 = vcgeq_u8(vg0, v_hi), mg1 = vcgeq_u8(vg1, v_hi);
                uint8x16_t mb0 = vcgeq_u8(vb0, v_hi), mb1 = vcgeq_u8(vb1, v_hi);
                uint8x16_t ma0 = vorrq_u8(vorrq_u8(mr0, mg0), mb0);
                uint8x16_t ma1 = vorrq_u8(vorrq_u8(mr1, mg1), mb1);
                uint8x16_t ms0 = vcleq_u8(vy0, v_lo), ms1 = vcleq_u8(vy1, v_lo);
                cr_n += wf_neon_count_mask_u8(mr0) + wf_neon_count_mask_u8(mr1);
                cg_n += wf_neon_count_mask_u8(mg0) + wf_neon_count_mask_u8(mg1);
                cb_n += wf_neon_count_mask_u8(mb0) + wf_neon_count_mask_u8(mb1);
                ca_n += wf_neon_count_mask_u8(ma0) + wf_neon_count_mask_u8(ma1);
                cs_n += wf_neon_count_mask_u8(ms0) + wf_neon_count_mask_u8(ms1);
                tot  += 32u;
            }

            u8 br0[16], bg0[16], bb0[16], br1[16], bg1[16], bb1[16];
            vst1q_u8(br0, vr0); vst1q_u8(bg0, vg0); vst1q_u8(bb0, vb0);
            vst1q_u8(br1, vr1); vst1q_u8(bg1, vg1); vst1q_u8(bb1, vb1);

            for (u32 k = 0u; k < 16u; k++) {
                u32 mpi = mp + k;
                u32 cx  = (mpi < 1024u) ? (u32)col_lut[mpi] : ((mpi * PR_LANE_W) / mp_w);
                if (cx >= PR_LANE_W) cx = PR_LANE_W - 1u;

                u32 ir0 = (u32)row_lut[br0[k]] * PR_LANE_W + cx;
                u32 ig0 = (u32)row_lut[bg0[k]] * PR_LANE_W + cx;
                u32 ib0 = (u32)row_lut[bb0[k]] * PR_LANE_W + cx;
                if (dens_r[ir0] < 255u) dens_r[ir0]++;
                if (dens_g[ig0] < 255u) dens_g[ig0]++;
                if (dens_b[ib0] < 255u) dens_b[ib0]++;

                u32 ir1 = (u32)row_lut[br1[k]] * PR_LANE_W + cx;
                u32 ig1 = (u32)row_lut[bg1[k]] * PR_LANE_W + cx;
                u32 ib1 = (u32)row_lut[bb1[k]] * PR_LANE_W + cx;
                if (dens_r[ir1] < 255u) dens_r[ir1]++;
                if (dens_g[ig1] < 255u) dens_g[ig1]++;
                if (dens_b[ib1] < 255u) dens_b[ib1]++;
            }
        }
#endif
        for (; mp < mp_w; mp++) {
            u32 off = mp * 4u;
            u8 r0, g0, b0, r1, g1, b1;
            u8 y0 = row[off + 1u];
            u8 y1 = row[off + 3u];
            wf_uyvy8_to_rgb_pair(row[off + 0u], y0, row[off + 2u], y1,
                                 &r0, &g0, &b0, &r1, &g1, &b1);
            if (out_stats) {
                u32 h0r = (r0 >= 242u), h0g = (g0 >= 242u), h0b = (b0 >= 242u);
                u32 h1r = (r1 >= 242u), h1g = (g1 >= 242u), h1b = (b1 >= 242u);
                cr_n += h0r + h1r;
                cg_n += h0g + h1g;
                cb_n += h0b + h1b;
                ca_n += (h0r | h0g | h0b) + (h1r | h1g | h1b);
                cs_n += (u32)(y0 <= 10u) + (u32)(y1 <= 10u);
                tot  += 2u;
            }
            u32 cx = (mp < 1024u) ? (u32)col_lut[mp] : ((mp * PR_LANE_W) / mp_w);
            if (cx >= PR_LANE_W) cx = PR_LANE_W - 1u;

            u32 ir0 = (u32)row_lut[r0] * PR_LANE_W + cx;
            u32 ig0 = (u32)row_lut[g0] * PR_LANE_W + cx;
            u32 ib0 = (u32)row_lut[b0] * PR_LANE_W + cx;
            if (dens_r[ir0] < 255u) dens_r[ir0]++;
            if (dens_g[ig0] < 255u) dens_g[ig0]++;
            if (dens_b[ib0] < 255u) dens_b[ib0]++;

            u32 ir1 = (u32)row_lut[r1] * PR_LANE_W + cx;
            u32 ig1 = (u32)row_lut[g1] * PR_LANE_W + cx;
            u32 ib1 = (u32)row_lut[b1] * PR_LANE_W + cx;
            if (dens_r[ir1] < 255u) dens_r[ir1]++;
            if (dens_g[ig1] < 255u) dens_g[ig1]++;
            if (dens_b[ib1] < 255u) dens_b[ib1]++;
        }
    }

    if (out_stats) {
        out_stats->total_px = tot;
        out_stats->clip_r   = cr_n;
        out_stats->clip_g   = cg_n;
        out_stats->clip_b   = cb_n;
        out_stats->crush_s  = cs_n;
        out_stats->clip_any = ca_n;
        wf_finalize_traffic_stats(out_stats);
    }

    /* Shade 256x128 3-Channel RGB Parade:
     *   x=0..1     : left border + margin
     *   x=2..85    : Red Parade   (84 px)
     *   x=86       : 1 px dark separator (#484C54)
     *   x=87..170  : Green Parade (84 px)
     *   x=171      : 1 px dark separator (#484C54)
     *   x=172..255 : Blue Parade  (84 px; right border on x=255 when empty) */
    const u32 r_clip = slog3_guides ? 8u  : 13u; /* ~94% / 90% IRE */
    const u32 r_q3   = 32u;                      /* 75% IRE */
    const u32 r_mid  = slog3_guides ? 75u : 64u; /* 41% S-Log3 18% grey / 50% IRE */
    const u32 r_q1   = 96u;                      /* 25% IRE */

    const u32 col_border = pack_rgba(0x80u, 0x80u, 0x80u, 0xD0u, fmt);
    const u32 col_sep    = pack_rgba(0x48u, 0x4Cu, 0x54u, 0xD8u, fmt);
    const u32 col_bg     = pack_rgba(0x08u, 0x0Au, 0x0Cu, 0xA4u, fmt);
    const u32 col_gclip  = pack_rgba(0xFFu, 0x40u, 0x40u, 0xC8u, fmt);
    const u32 col_gmid   = pack_rgba(0x40u, 0xE0u, 0x60u, 0xC0u, fmt);
    const u32 col_gstd   = pack_rgba(0x88u, 0x8Cu, 0x94u, 0xA8u, fmt);

    for (u32 wy = 0u; wy < WF_H; wy++) {
        u32 *drow = out_256x128 + wy * WF_W;
        u32 is_tb   = (wy == 0u || wy == WF_H - 1u);
        u32 is_clip = (wy == r_clip);
        u32 is_mid  = (wy == r_mid);
        u32 is_std  = (wy == r_q3 || wy == r_q1);
        u32 roff    = wy * PR_LANE_W;

        for (u32 wx = 0u; wx < WF_W; wx++) {
            u32 cnt = 0u;
            u32 lane = 3u;
            if (wx >= 2u && wx < 86u) {
                lane = 0u;
                cnt  = (u32)dens_r[roff + (wx - 2u)];
            } else if (wx >= 87u && wx < 171u) {
                lane = 1u;
                cnt  = (u32)dens_g[roff + (wx - 87u)];
            } else if (wx >= 172u && wx < 256u) {
                lane = 2u;
                cnt  = (u32)dens_b[roff + (wx - 172u)];
            }

            u32 px;
            if (cnt > 0u && !is_tb && wx < WF_W - 1u) {
                u32 v = 96u + cnt * 20u;
                if (v > 255u) v = 255u;
                u32 peak = (v > 180u) ? ((v - 180u) * 2u) : 0u;
                if (peak > 220u) peak = 220u;
                if (wy <= 6u) {
                    /* >= 95% IRE clip row: glow hot-white/amber */
                    px = pack_rgba(0xFFu, 0xE8u, 0xB8u, 0xFFu, fmt);
                } else if (lane == 0u) {
                    px = pack_rgba(v, peak, peak >> 1u, 0xFAu, fmt);       /* Red phosphor */
                } else if (lane == 1u) {
                    px = pack_rgba(peak >> 1u, v, peak, 0xFAu, fmt);       /* Green phosphor */
                } else {
                    px = pack_rgba(peak >> 1u, (v >> 2u) + (peak >> 1u), v, 0xFAu, fmt); /* Blue phosphor */
                }
            } else if (wx == 0u || wx == WF_W - 1u || is_tb) {
                px = col_border;
            } else if (wx == 86u || wx == 171u) {
                px = col_sep;
            } else if (is_clip && ((wx & 3u) < 2u)) {
                px = col_gclip;
            } else if (is_mid && ((wx & 3u) < 2u)) {
                px = col_gmid;
            } else if (is_std && ((wx & 3u) == 0u)) {
                px = col_gstd;
            } else {
                px = col_bg;
            }
            drow[wx] = px;
        }
    }

    /* Crisp 3x5 'R', 'G', 'B' mini badges in top-left of each lane */
    fc_draw_glyph_3x5(out_256x128, WF_W, WF_H, 4u,   3u, FC_GLYPH_R, 1u, pack_rgba(0xFFu, 0x58u, 0x58u, 0xFFu, fmt));
    fc_draw_glyph_3x5(out_256x128, WF_W, WF_H, 89u,  3u, FC_GLYPH_G, 1u, pack_rgba(0x48u, 0xF4u, 0x70u, 0xFFu, fmt));
    fc_draw_glyph_3x5(out_256x128, WF_W, WF_H, 174u, 3u, FC_GLYPH_B, 1u, pack_rgba(0x58u, 0xA8u, 0xFFu, 0xFFu, fmt));
}
