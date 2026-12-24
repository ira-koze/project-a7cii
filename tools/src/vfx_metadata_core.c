/*
 * vfx_metadata_core.c — Wave 32 Breakthrough #3:
 *                       Cooke /i + ARRI LDS-2 Style Live VFX Lens / Focus / IMU Sidecar Core
 * Target: Sony ILCE-7CM2 (a7C II, Firmware Ver. 2.01) — ARMv8.0-A Cortex-A53
 *
 * Pure freestanding C11 integer / fixed-point implementation:
 *   - 0 FP/SIMD instructions, 0 libc, 0 libm, 0 malloc, 0 mutable globals, 0 NVRAM, 0 PII.
 */
#include "vfx_metadata_core.h"

/* =========================================================================
 * 1. Pure Freestanding Fixed-Point Formatting Helpers (0 libc, 0 FP)
 * ========================================================================= */
static uint32_t vx_app_ch(char *dst, uint32_t pos, uint32_t cap, char c) {
    if (pos + 1u < cap) {
        dst[pos++] = c;
        dst[pos] = '\0';
    }
    return pos;
}

static uint32_t vx_app_str(char *dst, uint32_t pos, uint32_t cap, const char *s) {
    if (!s) return pos;
    while (*s && pos + 1u < cap) {
        dst[pos++] = *s++;
    }
    if (cap > 0u) dst[pos] = '\0';
    return pos;
}

static uint32_t vx_app_u32(char *dst, uint32_t pos, uint32_t cap, uint32_t v) {
    char tmp[12];
    uint32_t n = 0u;
    if (v == 0u) return vx_app_ch(dst, pos, cap, '0');
    while (v > 0u && n < 10u) {
        tmp[n++] = (char)('0' + (v % 10u));
        v /= 10u;
    }
    while (n > 0u) pos = vx_app_ch(dst, pos, cap, tmp[--n]);
    return pos;
}

static uint32_t vx_app_i32(char *dst, uint32_t pos, uint32_t cap, int32_t v) {
    if (v < 0) {
        pos = vx_app_ch(dst, pos, cap, '-');
        uint32_t mag = (uint32_t)(-(v + 1)) + 1u;
        return vx_app_u32(dst, pos, cap, mag);
    }
    return vx_app_u32(dst, pos, cap, (uint32_t)v);
}

static uint32_t vx_app_u2(char *dst, uint32_t pos, uint32_t cap, uint32_t v) {
    v %= 100u;
    pos = vx_app_ch(dst, pos, cap, (char)('0' + (v / 10u)));
    pos = vx_app_ch(dst, pos, cap, (char)('0' + (v % 10u)));
    return pos;
}

static uint32_t vx_app_fixed1_s(char *dst, uint32_t pos, uint32_t cap, int32_t val_x10) {
    uint32_t mag;
    if (val_x10 < 0) {
        pos = vx_app_ch(dst, pos, cap, '-');
        mag = (uint32_t)(-(val_x10 + 1)) + 1u;
    } else {
        mag = (uint32_t)val_x10;
    }
    pos = vx_app_u32(dst, pos, cap, mag / 10u);
    pos = vx_app_ch(dst, pos, cap, '.');
    pos = vx_app_ch(dst, pos, cap, (char)('0' + (mag % 10u)));
    return pos;
}

static uint32_t vx_app_fixed2_u(char *dst, uint32_t pos, uint32_t cap, uint32_t val_x100) {
    pos = vx_app_u32(dst, pos, cap, val_x100 / 100u);
    pos = vx_app_ch(dst, pos, cap, '.');
    uint32_t frac = val_x100 % 100u;
    pos = vx_app_ch(dst, pos, cap, (char)('0' + (frac / 10u)));
    pos = vx_app_ch(dst, pos, cap, (char)('0' + (frac % 10u)));
    return pos;
}

static uint32_t vx_app_fixed3_u(char *dst, uint32_t pos, uint32_t cap, uint32_t val_x1000) {
    pos = vx_app_u32(dst, pos, cap, val_x1000 / 1000u);
    pos = vx_app_ch(dst, pos, cap, '.');
    uint32_t frac = val_x1000 % 1000u;
    pos = vx_app_ch(dst, pos, cap, (char)('0' + (frac / 100u)));
    pos = vx_app_ch(dst, pos, cap, (char)('0' + ((frac / 10u) % 10u)));
    pos = vx_app_ch(dst, pos, cap, (char)('0' + (frac % 10u)));
    return pos;
}

static uint32_t vx_app_tc(char *dst, uint32_t pos, uint32_t cap, const vfx_frame_t *f) {
    char sep = f->tc_drop ? ';' : ':';
    pos = vx_app_u2(dst, pos, cap, f->tc_hh % 24u);
    pos = vx_app_ch(dst, pos, cap, ':');
    pos = vx_app_u2(dst, pos, cap, f->tc_mm % 60u);
    pos = vx_app_ch(dst, pos, cap, ':');
    pos = vx_app_u2(dst, pos, cap, f->tc_ss % 60u);
    pos = vx_app_ch(dst, pos, cap, sep);
    pos = vx_app_u2(dst, pos, cap, f->tc_ff % 60u);
    return pos;
}

/* =========================================================================
 * 2. Sanitization, Safe Paths & IMX710 Sensor Geometry
 * ========================================================================= */
void vfx_sanitize_clip_stem(const char *raw, char out_stem[VFX_CLIP_STEM_MAX]) {
    if (!out_stem) return;
    uint32_t start = 0u, end = 0u;
    if (raw) {
        for (uint32_t i = 0u; i < 64u && raw[i] != '\0'; ++i) {
            if (raw[i] == '/' || raw[i] == '\\') start = i + 1u;
            end = i + 1u;
        }
        uint32_t dot = end;
        for (uint32_t i = start; i < end; ++i) {
            if (raw[i] == '.') { dot = i; break; }
        }
        end = dot;
    }

    uint32_t p = 0u;
    int has_alnum = 0;
    for (uint32_t i = start; i < end && p + 1u < VFX_CLIP_STEM_MAX; ++i) {
        char c = raw[i];
        int is_an = ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9'));
        if (is_an || c == '_' || c == '-') {
            out_stem[p++] = c;
            if (is_an) has_alnum = 1;
        }
    }
    out_stem[p] = '\0';

    if (!has_alnum) {
        static const char def[] = "CLIP_0001";
        uint32_t k = 0u;
        while (def[k] != '\0' && k + 1u < VFX_CLIP_STEM_MAX) {
            out_stem[k] = def[k];
            k++;
        }
        out_stem[k] = '\0';
    }
}

static int vx_root_unsafe(const char *s) {
    if (!s || s[0] == '\0') return 1;
    for (uint32_t i = 0u; s[i] != '\0'; ++i) {
        uint8_t c = (uint8_t)s[i];
        if (c < 0x20u || c >= 0x7Fu || c == '\\') return 1;
        if (s[i] == '.' && s[i + 1u] == '.') return 1;
    }
    return 0;
}

int vfx_format_sd_path(const char *sd_root, const char *clip_stem, int is_csv, char out_path[VFX_PATH_MAX]) {
    if (!out_path) return 0;
    out_path[0] = '\0';
    const char *root = sd_root ? sd_root : "/mnt/sd";
    if (vx_root_unsafe(root)) return 0;

    uint32_t rlen = 0u;
    while (root[rlen] != '\0' && rlen < 64u) rlen++;
    if (rlen == 0u || rlen >= 64u) return 0;
    while (rlen > 1u && root[rlen - 1u] == '/') rlen--;

    char clean[VFX_CLIP_STEM_MAX];
    vfx_sanitize_clip_stem(clip_stem, clean);

    uint32_t p = 0u;
    for (uint32_t i = 0u; i < rlen && p + 1u < VFX_PATH_MAX; ++i) out_path[p++] = root[i];
    out_path[p] = '\0';
    p = vx_app_str(out_path, p, VFX_PATH_MAX, "/PRIVATE/CINEMALAB/");
    p = vx_app_str(out_path, p, VFX_PATH_MAX, clean);
    p = vx_app_str(out_path, p, VFX_PATH_MAX, is_csv ? "_VFX.CSV" : "_VFX.JSON");
    return (p + 1u < VFX_PATH_MAX) ? 1 : 0;
}

void vfx_og_sensor_dims_x10(uint8_t og_mode, uint32_t *out_w_x10, uint32_t *out_h_x10) {
    uint32_t w = 356u, h = 200u; /* Default: IMX710 Full-Frame 16:9 (35.6 x 20.0 mm) */
    if (og_mode == (uint8_t)VFX_OG_3_2)            { w = 356u; h = 238u; }
    else if (og_mode == (uint8_t)VFX_OG_4_3_ANA)   { w = 317u; h = 238u; }
    else if (og_mode == (uint8_t)VFX_OG_240_SCOPE) { w = 356u; h = 148u; }
    else if (og_mode == (uint8_t)VFX_OG_APSC_16_9) { w = 233u; h = 131u; }
    else if (og_mode == (uint8_t)VFX_OG_APSC_3_2)  { w = 233u; h = 155u; }
    if (out_w_x10) *out_w_x10 = w;
    if (out_h_x10) *out_h_x10 = h;
}

const char *vfx_og_mode_label(uint8_t og_mode) {
    if (og_mode == (uint8_t)VFX_OG_3_2)       return "3:2_OG";
    if (og_mode == (uint8_t)VFX_OG_4_3_ANA)   return "4:3_ANA";
    if (og_mode == (uint8_t)VFX_OG_240_SCOPE) return "2.40_SCOPE";
    if (og_mode == (uint8_t)VFX_OG_APSC_16_9) return "APSC_16:9";
    if (og_mode == (uint8_t)VFX_OG_APSC_3_2)  return "APSC_3:2_OG";
    return "16:9_FF";
}

uint16_t vfx_shutter_to_deg_x10(uint32_t shutter_num, uint32_t shutter_den, uint32_t fps_x1000) {
    if (shutter_num == 0u || shutter_den == 0u || fps_x1000 == 0u) return 1800u;
    uint64_t num = 3600ULL * (uint64_t)fps_x1000 * (uint64_t)shutter_num;
    uint64_t den = 1000ULL * (uint64_t)shutter_den;
    uint64_t deg10 = (num + (den >> 1u)) / den;
    if (deg10 < 1u) deg10 = 1u;
    if (deg10 > 3600u) deg10 = 3600u;
    return (uint16_t)deg10;
}

void vfx_tc_advance(uint8_t *hh, uint8_t *mm, uint8_t *ss, uint8_t *ff,
                    uint32_t timebase, uint8_t drop_frame) {
    if (!hh || !mm || !ss || !ff) return;
    if (timebase < 24u || timebase > 60u) timebase = 24u;
    uint32_t h = *hh, m = *mm, s = *ss, f = *ff;
    f++;
    if (f >= timebase) {
        f = 0u;
        s++;
        if (s >= 60u) {
            s = 0u;
            m++;
            if (m >= 60u) {
                m = 0u;
                h = (h + 1u) % 24u;
            }
            /* SMPTE ST 12-1 Drop-Frame skip: drop 2 frames (30) or 4 frames (60) at non-10th min */
            if (drop_frame && (m % 10u) != 0u) {
                if (timebase == 30u) f = 2u;
                else if (timebase == 60u) f = 4u;
            }
        }
    }
    *hh = (uint8_t)h;
    *mm = (uint8_t)m;
    *ss = (uint8_t)s;
    *ff = (uint8_t)f;
}

/* =========================================================================
 * 3. Bounded Per-Frame Ring Buffer (0 malloc)
 * ========================================================================= */
void vfx_ring_init(vfx_ring_t *r, const char *clip_stem, uint32_t fps_x1000,
                   uint8_t og_mode, uint16_t dsq_ratio_x100) {
    if (!r) return;
    vfx_sanitize_clip_stem(clip_stem, r->meta.clip_stem);
    r->meta.fps_x1000      = (fps_x1000 >= 1000u && fps_x1000 <= 240000u) ? fps_x1000 : 23976u;
    r->meta.og_mode        = (og_mode <= (uint8_t)VFX_OG_APSC_3_2) ? og_mode : (uint8_t)VFX_OG_16_9;
    r->meta.dsq_ratio_x100 = (dsq_ratio_x100 >= 100u && dsq_ratio_x100 <= 300u) ? dsq_ratio_x100 : 100u;
    r->meta.pad0           = 0u;
    r->head                = 0u;
    r->tail                = 0u;
    r->count               = 0u;
    r->total_pushed        = 0u;
    r->dropped             = 0u;
}

static void vx_copy_frame(vfx_frame_t *dst, const vfx_frame_t *src) {
    dst->frame_idx       = src->frame_idx;
    dst->focal_mm_x10    = src->focal_mm_x10;
    dst->focus_mm        = src->focus_mm;
    dst->fstop_x10       = src->fstop_x10;
    dst->pitch_deg_x10   = src->pitch_deg_x10;
    dst->roll_deg_x10    = src->roll_deg_x10;
    dst->shutter_deg_x10 = src->shutter_deg_x10;
    dst->dsq_ratio_x100  = src->dsq_ratio_x100;
    dst->og_mode         = src->og_mode;
    dst->tc_hh           = src->tc_hh;
    dst->tc_mm           = src->tc_mm;
    dst->tc_ss           = src->tc_ss;
    dst->tc_ff           = src->tc_ff;
    dst->tc_drop         = src->tc_drop;
    dst->pad[0]          = 0u;
    dst->pad[1]          = 0u;
    dst->pad[2]          = 0u;
    dst->pad[3]          = 0u;
}

void vfx_ring_push(vfx_ring_t *r, const vfx_frame_t *f) {
    if (!r || !f) return;
    vfx_frame_t *dst = &r->frames[r->head];
    vx_copy_frame(dst, f);
    if (dst->pitch_deg_x10 < -1800) dst->pitch_deg_x10 = -1800;
    if (dst->pitch_deg_x10 >  1800) dst->pitch_deg_x10 =  1800;
    if (dst->roll_deg_x10  < -1800) dst->roll_deg_x10  = -1800;
    if (dst->roll_deg_x10  >  1800) dst->roll_deg_x10  =  1800;
    if (dst->dsq_ratio_x100 < 100u || dst->dsq_ratio_x100 > 300u) {
        dst->dsq_ratio_x100 = r->meta.dsq_ratio_x100;
    }

    r->head = (r->head + 1u) & (VFX_RING_CAP - 1u);
    if (r->count == VFX_RING_CAP) {
        r->tail = (r->tail + 1u) & (VFX_RING_CAP - 1u);
        r->dropped++;
    } else {
        r->count++;
    }
    r->total_pushed++;
}

int vfx_ring_peek(const vfx_ring_t *r, uint32_t rel_idx, vfx_frame_t *out) {
    if (!r || !out || rel_idx >= r->count) return 0;
    uint32_t idx = (r->tail + rel_idx) & (VFX_RING_CAP - 1u);
    vx_copy_frame(out, &r->frames[idx]);
    return 1;
}

int vfx_ring_pop(vfx_ring_t *r, vfx_frame_t *out) {
    if (!r || !out || r->count == 0u) return 0;
    vx_copy_frame(out, &r->frames[r->tail]);
    r->tail = (r->tail + 1u) & (VFX_RING_CAP - 1u);
    r->count--;
    return 1;
}

/* =========================================================================
 * 4. Freestanding `a7cii.vfx.v1` JSON & CSV Emitters (0 FP, 0 PII)
 * ========================================================================= */
uint32_t vfx_format_json_header(char *out, uint32_t cap, const vfx_ring_t *r) {
    if (!out || !r || cap < 256u) return 0u;
    uint32_t sw_x10 = 356u, sh_x10 = 200u;
    vfx_og_sensor_dims_x10(r->meta.og_mode, &sw_x10, &sh_x10);

    uint32_t p = 0u;
    out[0] = '\0';
    p = vx_app_str(out, p, cap, "{\n  \"schema\": \"a7cii.vfx.v1\",\n");
    p = vx_app_str(out, p, cap, "  \"camera\": \"ILCE-7CM2\",\n");
    p = vx_app_str(out, p, cap, "  \"firmware\": \"2.01\",\n");
    p = vx_app_str(out, p, cap, "  \"privacy_redacted\": true,\n");
    p = vx_app_str(out, p, cap, "  \"clip\": \"");
    p = vx_app_str(out, p, cap, r->meta.clip_stem);
    p = vx_app_str(out, p, cap, "\",\n  \"fps\": ");
    p = vx_app_fixed3_u(out, p, cap, r->meta.fps_x1000);
    p = vx_app_str(out, p, cap, ",\n  \"fps_x1000\": ");
    p = vx_app_u32(out, p, cap, r->meta.fps_x1000);
    p = vx_app_str(out, p, cap, ",\n  \"sensor_w_mm\": ");
    p = vx_app_fixed1_s(out, p, cap, (int32_t)sw_x10);
    p = vx_app_str(out, p, cap, ",\n  \"sensor_h_mm\": ");
    p = vx_app_fixed1_s(out, p, cap, (int32_t)sh_x10);
    p = vx_app_str(out, p, cap, ",\n  \"og_mode\": \"");
    p = vx_app_str(out, p, cap, vfx_og_mode_label(r->meta.og_mode));
    p = vx_app_str(out, p, cap, "\",\n  \"og_mode_id\": ");
    p = vx_app_u32(out, p, cap, (uint32_t)r->meta.og_mode);
    p = vx_app_str(out, p, cap, ",\n  \"anamorphic_par\": ");
    p = vx_app_fixed2_u(out, p, cap, (uint32_t)r->meta.dsq_ratio_x100);
    p = vx_app_str(out, p, cap, ",\n  \"dsq_ratio_x100\": ");
    p = vx_app_u32(out, p, cap, (uint32_t)r->meta.dsq_ratio_x100);
    p = vx_app_str(out, p, cap, ",\n  \"frame_count\": ");
    p = vx_app_u32(out, p, cap, r->count);
    p = vx_app_str(out, p, cap, ",\n  \"dropped_frames\": ");
    p = vx_app_u32(out, p, cap, r->dropped);
    p = vx_app_str(out, p, cap, ",\n  \"frames\": [\n");
    return (p + 1u < cap) ? p : 0u;
}

uint32_t vfx_format_json_frame(char *out, uint32_t cap, const vfx_frame_t *f, int with_leading_comma) {
    if (!out || !f || cap < 320u) return 0u;
    uint32_t f_mm = (f->focus_mm == VFX_FOCUS_INF_MM || f->focus_mm > VFX_FOCUS_INF_JSON_MM)
                  ? VFX_FOCUS_INF_JSON_MM : f->focus_mm;

    uint32_t p = 0u;
    out[0] = '\0';
    if (with_leading_comma) {
        p = vx_app_str(out, p, cap, ",\n");
    }
    p = vx_app_str(out, p, cap, "    {\"frame\": ");
    p = vx_app_u32(out, p, cap, f->frame_idx);
    p = vx_app_str(out, p, cap, ", \"frame_idx\": ");
    p = vx_app_u32(out, p, cap, f->frame_idx);
    p = vx_app_str(out, p, cap, ", \"smpte_tc\": \"");
    p = vx_app_tc(out, p, cap, f);
    p = vx_app_str(out, p, cap, "\", \"focal_mm\": ");
    p = vx_app_fixed1_s(out, p, cap, (int32_t)f->focal_mm_x10);
    p = vx_app_str(out, p, cap, ", \"focal_mm_x10\": ");
    p = vx_app_u32(out, p, cap, f->focal_mm_x10);
    p = vx_app_str(out, p, cap, ", \"focus_m\": ");
    p = vx_app_fixed3_u(out, p, cap, f_mm);
    p = vx_app_str(out, p, cap, ", \"focus_mm\": ");
    p = vx_app_u32(out, p, cap, f_mm);
    p = vx_app_str(out, p, cap, ", \"fstop\": ");
    p = vx_app_fixed1_s(out, p, cap, (int32_t)f->fstop_x10);
    p = vx_app_str(out, p, cap, ", \"fstop_x10\": ");
    p = vx_app_u32(out, p, cap, (uint32_t)f->fstop_x10);
    p = vx_app_str(out, p, cap, ", \"pitch_deg\": ");
    p = vx_app_fixed1_s(out, p, cap, (int32_t)f->pitch_deg_x10);
    p = vx_app_str(out, p, cap, ", \"pitch_deg_x10\": ");
    p = vx_app_i32(out, p, cap, (int32_t)f->pitch_deg_x10);
    p = vx_app_str(out, p, cap, ", \"roll_deg\": ");
    p = vx_app_fixed1_s(out, p, cap, (int32_t)f->roll_deg_x10);
    p = vx_app_str(out, p, cap, ", \"roll_deg_x10\": ");
    p = vx_app_i32(out, p, cap, (int32_t)f->roll_deg_x10);
    p = vx_app_str(out, p, cap, ", \"shutter_deg\": ");
    p = vx_app_fixed1_s(out, p, cap, (int32_t)f->shutter_deg_x10);
    p = vx_app_str(out, p, cap, ", \"shutter_deg_x10\": ");
    p = vx_app_u32(out, p, cap, (uint32_t)f->shutter_deg_x10);
    p = vx_app_str(out, p, cap, ", \"og_mode\": ");
    p = vx_app_u32(out, p, cap, (uint32_t)f->og_mode);
    p = vx_app_str(out, p, cap, ", \"dsq_ratio_x100\": ");
    p = vx_app_u32(out, p, cap, (uint32_t)f->dsq_ratio_x100);
    p = vx_app_ch(out, p, cap, '}');
    return (p + 1u < cap) ? p : 0u;
}

uint32_t vfx_format_json_footer(char *out, uint32_t cap) {
    if (!out || cap < 16u) return 0u;
    out[0] = '\0';
    return vx_app_str(out, 0u, cap, "\n  ]\n}\n");
}

uint32_t vfx_format_json_doc(char *out, uint32_t cap, const vfx_ring_t *r) {
    if (!out || !r || cap < 512u) return 0u;
    uint32_t pos = vfx_format_json_header(out, cap, r);
    if (pos == 0u) return 0u;
    for (uint32_t i = 0u; i < r->count; ++i) {
        vfx_frame_t f;
        if (!vfx_ring_peek(r, i, &f)) break;
        uint32_t n = vfx_format_json_frame(out + pos, cap - pos, &f, (i > 0u) ? 1 : 0);
        if (n == 0u) return 0u;
        pos += n;
    }
    uint32_t fn = vfx_format_json_footer(out + pos, cap - pos);
    if (fn == 0u) return 0u;
    return pos + fn;
}

uint32_t vfx_format_csv_row(char *out, uint32_t cap, const vfx_frame_t *f) {
    if (!out || !f || cap < 80u) return 0u;
    uint32_t f_mm = (f->focus_mm == VFX_FOCUS_INF_MM || f->focus_mm > VFX_FOCUS_INF_JSON_MM)
                  ? VFX_FOCUS_INF_JSON_MM : f->focus_mm;
    uint32_t p = 0u;
    out[0] = '\0';
    p = vx_app_u32(out, p, cap, f->frame_idx);
    p = vx_app_ch(out, p, cap, ',');
    p = vx_app_tc(out, p, cap, f);
    p = vx_app_ch(out, p, cap, ',');
    p = vx_app_u32(out, p, cap, f->focal_mm_x10);
    p = vx_app_ch(out, p, cap, ',');
    p = vx_app_u32(out, p, cap, f_mm);
    p = vx_app_ch(out, p, cap, ',');
    p = vx_app_u32(out, p, cap, (uint32_t)f->fstop_x10);
    p = vx_app_ch(out, p, cap, ',');
    p = vx_app_i32(out, p, cap, (int32_t)f->pitch_deg_x10);
    p = vx_app_ch(out, p, cap, ',');
    p = vx_app_i32(out, p, cap, (int32_t)f->roll_deg_x10);
    p = vx_app_ch(out, p, cap, ',');
    p = vx_app_u32(out, p, cap, (uint32_t)f->shutter_deg_x10);
    p = vx_app_ch(out, p, cap, ',');
    p = vx_app_u32(out, p, cap, (uint32_t)f->og_mode);
    p = vx_app_ch(out, p, cap, ',');
    p = vx_app_u32(out, p, cap, (uint32_t)f->dsq_ratio_x100);
    p = vx_app_ch(out, p, cap, '\n');
    return (p + 1u < cap) ? p : 0u;
}

uint32_t vfx_format_csv_doc(char *out, uint32_t cap, const vfx_ring_t *r) {
    if (!out || !r || cap < 160u) return 0u;
    out[0] = '\0';
    uint32_t pos = vx_app_str(out, 0u, cap, VFX_CSV_HEADER);
    if (pos + 1u >= cap) return 0u;
    for (uint32_t i = 0u; i < r->count; ++i) {
        vfx_frame_t f;
        if (!vfx_ring_peek(r, i, &f)) break;
        uint32_t n = vfx_format_csv_row(out + pos, cap - pos, &f);
        if (n == 0u) return 0u;
        pos += n;
    }
    return pos;
}

/* =========================================================================
 * 5. Direct AArch64 Atomic SD Sidecar Writer (O_DIRECTORY = 0x4000, 0 M4ROOT)
 * ========================================================================= */
#if defined(__aarch64__) && !defined(HOST_TEST)
static inline long vx_sc1(long n, long a) {
    register long x8 __asm__("x8") = n, x0 __asm__("x0") = a;
    __asm__ volatile("svc #0" : "+r"(x0) : "r"(x8) : "memory", "cc");
    return x0;
}
static inline long vx_sc3(long n, long a, long b, long c) {
    register long x8 __asm__("x8") = n, x0 __asm__("x0") = a, x1 __asm__("x1") = b, x2 __asm__("x2") = c;
    __asm__ volatile("svc #0" : "+r"(x0) : "r"(x8), "r"(x1), "r"(x2) : "memory", "cc");
    return x0;
}
static inline long vx_sc4(long n, long a, long b, long c, long d) {
    register long x8 __asm__("x8") = n, x0 __asm__("x0") = a, x1 __asm__("x1") = b, x2 __asm__("x2") = c, x3 __asm__("x3") = d;
    __asm__ volatile("svc #0" : "+r"(x0) : "r"(x8), "r"(x1), "r"(x2), "r"(x3) : "memory", "cc");
    return x0;
}

static int vx_write_all_a64(long fd, const char *buf, uint32_t len, uint32_t *tot) {
    uint32_t off = 0u;
    while (off < len) {
        long w = vx_sc3(VFX_A64_NR_WRITE, fd, (long)(buf + off), (long)(len - off));
        if (w <= 0) return 0;
        off += (uint32_t)w;
    }
    if (tot) *tot += len;
    return 1;
}

int vfx_write_sd_json_a64(const vfx_ring_t *r, uint32_t *out_bytes_written) {
    if (out_bytes_written) *out_bytes_written = 0u;
    if (!r) return 0;

    static const char r0[] = "/mnt/sd";
    static const char r1[] = "/mnt/sd0";
    const char *root = 0;

    long dfd = vx_sc3(VFX_A64_NR_OPENAT, VFX_A64_AT_FDCWD, (long)r0,
                      VFX_A64_O_RDONLY | VFX_A64_O_DIRECTORY);
    if (dfd >= 0) {
        (void)vx_sc1(VFX_A64_NR_CLOSE, dfd);
        root = r0;
    } else {
        dfd = vx_sc3(VFX_A64_NR_OPENAT, VFX_A64_AT_FDCWD, (long)r1,
                     VFX_A64_O_RDONLY | VFX_A64_O_DIRECTORY);
        if (dfd >= 0) {
            (void)vx_sc1(VFX_A64_NR_CLOSE, dfd);
            root = r1;
        }
    }
    if (!root) return 0;

    char d_priv[64], d_lab[80];
    uint32_t p = 0u;
    p = vx_app_str(d_priv, p, sizeof(d_priv), root);
    (void)vx_app_str(d_priv, p, sizeof(d_priv), "/PRIVATE");
    p = 0u;
    p = vx_app_str(d_lab, p, sizeof(d_lab), d_priv);
    (void)vx_app_str(d_lab, p, sizeof(d_lab), "/CINEMALAB");

    (void)vx_sc3(VFX_A64_NR_MKDIRAT, VFX_A64_AT_FDCWD, (long)d_priv, 0755);
    long mr = vx_sc3(VFX_A64_NR_MKDIRAT, VFX_A64_AT_FDCWD, (long)d_lab, 0755);
    if (mr < 0 && mr != -17L /* EEXIST */) return 0;

    char final_path[VFX_PATH_MAX];
    char tmp_path[VFX_PATH_MAX];
    if (!vfx_format_sd_path(root, r->meta.clip_stem, 0, final_path)) return 0;
    uint32_t tp = vx_app_str(tmp_path, 0u, sizeof(tmp_path), final_path);
    (void)vx_app_str(tmp_path, tp, sizeof(tmp_path), ".TMP");

    long fd = vx_sc4(VFX_A64_NR_OPENAT, VFX_A64_AT_FDCWD, (long)tmp_path, VFX_A64_O_WR_NEW, 0644);
    if (fd < 0) return 0;

    char chunk[640];
    uint32_t total_w = 0u;
    int ok = 1;

    uint32_t hlen = vfx_format_json_header(chunk, sizeof(chunk), r);
    if (hlen == 0u || !vx_write_all_a64(fd, chunk, hlen, &total_w)) ok = 0;

    for (uint32_t i = 0u; ok && i < r->count; ++i) {
        vfx_frame_t f;
        if (!vfx_ring_peek(r, i, &f)) { ok = 0; break; }
        uint32_t flen = vfx_format_json_frame(chunk, sizeof(chunk), &f, (i > 0u) ? 1 : 0);
        if (flen == 0u || !vx_write_all_a64(fd, chunk, flen, &total_w)) ok = 0;
    }

    if (ok) {
        uint32_t elen = vfx_format_json_footer(chunk, sizeof(chunk));
        if (elen == 0u || !vx_write_all_a64(fd, chunk, elen, &total_w)) ok = 0;
    }

    if (ok) (void)vx_sc1(VFX_A64_NR_FSYNC, fd);
    (void)vx_sc1(VFX_A64_NR_CLOSE, fd);

    if (!ok) {
        (void)vx_sc3(VFX_A64_NR_UNLINKAT, VFX_A64_AT_FDCWD, (long)tmp_path, 0L);
        return 0;
    }
    long rr = vx_sc4(VFX_A64_NR_RENAMEAT, VFX_A64_AT_FDCWD, (long)tmp_path,
                     VFX_A64_AT_FDCWD, (long)final_path);
    if (rr < 0) {
        (void)vx_sc3(VFX_A64_NR_UNLINKAT, VFX_A64_AT_FDCWD, (long)tmp_path, 0L);
        return 0;
    }
    if (out_bytes_written) *out_bytes_written = total_w;
    return 1;
}
#endif
