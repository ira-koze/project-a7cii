/*
 * cinema_hud_pro.c — Wave 19 Cinema Optics Telemetry Pro HUD & Fixed-Point DoF Engine
 * Target: Sony ILCE-7CM2 (a7C II, Ver. 2.01)
 *
 * Compile for camera PIC audit:
 *   zig cc -target aarch64-linux-gnu -mcpu=cortex_a53 -Os -ffreestanding -fno-builtin
 *          -fno-stack-protector -fno-jump-tables -fno-asynchronous-unwind-tables
 *          -fPIC -c cinema_hud_pro.c
 *
 * Verified properties:
 *   - 0 ADRP, 0 ADR, 0 ARMv8.1 LSE, 0 .data, 0 .bss, 0 .rodata, 0 libc, 0 floating-point!
 *   - Strictly read-only appFw.so sampling (0 writes to appFw.so / NVRAM / IBIS).
 *   - Hard y >= 52 pixel clamp inside chp_put_px (top Sony bar y = 0..51 untouchable).
 *   - Hard DISP == NO_INFO (1) / MONITOR_OFF (6) / non-LiveView suppression (0 pixels).
 */
#include "cinema_hud_pro.h"

/* -------------------------------------------------------------------------
 * 1. Read-Only Ver. 2.01 appFw.so Telemetry Sampler
 * ------------------------------------------------------------------------- */
static inline chp_u32 rd_u32(const chp_u8 *base, chp_u32 off) {
    return *(const volatile chp_u32 *)(base + off);
}
static inline chp_s32 rd_s32(const chp_u8 *base, chp_u32 off) {
    return *(const volatile chp_s32 *)(base + off);
}
static inline chp_u16 rd_u16(const chp_u8 *base, chp_u32 off) {
    return *(const volatile chp_u16 *)(base + off);
}

void chp_sample_from_appfw(const chp_u8 *appfw_base, chp_u32 top_screen_id, struct chp_telemetry *out) {
    if (!appfw_base || !out) return;

    chp_u32 sysmode     = rd_u32(appfw_base, CHP_OFF_SYSMODE);
    chp_u32 display_out = rd_u32(appfw_base, CHP_OFF_DISPLAY_OUT);
    chp_u32 apsc_mode   = rd_u32(appfw_base, CHP_OFF_APSC_MODE);

    chp_u32 disp_off;
    if (display_out == 0u) {
        disp_off = (sysmode == 3u) ? CHP_OFF_DISP_MOVIE_EVF : CHP_OFF_DISP_STILL_EVF;
    } else {
        disp_off = (sysmode == 3u) ? CHP_OFF_DISP_MOVIE_MON : CHP_OFF_DISP_STILL_MON;
    }

    chp_u16 fno = rd_u16(appfw_base, CHP_OFF_APERTURE_FNO);
    if (fno == 0u) {
        chp_u32 cine = rd_u32(appfw_base, CHP_OFF_CINE_IRIS);
        if (cine > 0u && cine <= 640u) fno = (chp_u16)cine;
    }

    chp_s32 fdist = rd_s32(appfw_base, CHP_OFF_FOCUS_DIST_MM);
    chp_u32 fdist_u = (fdist < 0) ? CHP_DIST_INF_MM : (chp_u32)fdist;

    chp_s32 pitch = rd_s32(appfw_base, CHP_OFF_LEVEL_PITCH);
    chp_s32 roll  = rd_s32(appfw_base, CHP_OFF_LEVEL_ROLL);
    if (pitch < -90) pitch = -90;
    if (pitch > 90)  pitch = 90;
    if (roll < -180) roll = -180;
    if (roll > 180)  roll = 180;

    out->focal_mm      = rd_u32(appfw_base, CHP_OFF_FOCAL_MM);
    out->focal_35mm    = rd_u32(appfw_base, CHP_OFF_FOCAL_35MM);
    out->aperture_x10  = fno;
    out->apsc_mode     = (chp_u16)(apsc_mode ? 1u : 0u);
    out->focus_dist_mm = fdist_u;
    out->focus_pos_cur = rd_u32(appfw_base, CHP_OFF_FOCUS_POS_CUR);
    out->focus_pos_max = rd_u32(appfw_base, CHP_OFF_FOCUS_POS_MAX);
    out->imager_temp_c = rd_s32(appfw_base, CHP_OFF_IMAGER_TEMP_C);
    out->board_temp_c  = rd_s32(appfw_base, CHP_OFF_BOARD_TEMP_C);
    out->temp_warn_box = rd_u32(appfw_base, CHP_OFF_TEMP_STATE_BOX) |
                         rd_u32(appfw_base, CHP_OFF_TEMP_WARN_MAIN);
    out->batt_pct      = rd_s32(appfw_base, CHP_OFF_BATT_REMAIN);
    out->batt_mv       = rd_u32(appfw_base, CHP_OFF_BATT_VOLT_MV);
    out->pitch_deg     = pitch;
    out->roll_deg      = roll;
    out->disp_mode     = rd_u32(appfw_base, disp_off);
    out->sysmode       = sysmode;
    out->display_out   = display_out;
    out->top_screen_id = top_screen_id;
}

int chp_should_render(const struct chp_telemetry *t) {
    if (!t) return 0;
    /* Strictly suppress on DISP = No Disp. Info (1) or Monitor Off (6) */
    if (t->disp_mode == CHP_DISP_NO_INFO || t->disp_mode == CHP_DISP_MONITOR_OFF) {
        return 0;
    }
    if (t->top_screen_id >= 32u) return 0;
    chp_u32 mask = (t->display_out == 0u) ? CHP_LIVEVIEW_MASK_EVF : CHP_LIVEVIEW_MASK_LCD;
    return ((mask >> t->top_screen_id) & 1u) ? 1 : 0;
}

/* -------------------------------------------------------------------------
 * 2. Pure 64-Bit Fixed-Point Optical Depth-of-Field & Hyperfocal Calculator
 * ------------------------------------------------------------------------- */
void chp_calc_dof(chp_u32 focal_mm, chp_u16 aperture_x10, chp_u32 focus_dist_mm,
                  chp_u32 coc_um, struct chp_dof_result *out) {
    if (!out) return;
    out->hyperfocal_mm = 0u;
    out->near_mm       = 0u;
    out->far_mm        = CHP_DIST_INF_MM;
    out->total_dof_mm  = CHP_DIST_INF_MM;
    out->coc_um        = coc_um;
    out->valid         = 0u;
    out->is_hyperfocal = 0u;
    out->pad           = 0u;

    if (focal_mm < 4u || focal_mm > 2000u ||
        aperture_x10 < 5u || aperture_x10 > 1280u ||
        coc_um < 5u || coc_um > 100u) {
        return;
    }

    /* H_mm = round((f_mm^2 * 10000) / (aperture_x10 * coc_um)) + f_mm */
    chp_u64 f   = (chp_u64)focal_mm;
    chp_u64 num = f * f * 10000ULL;
    chp_u64 den = (chp_u64)aperture_x10 * (chp_u64)coc_um;
    chp_u64 h   = (num + (den >> 1)) / den + f;
    if (h >= (chp_u64)CHP_DIST_INF_MM) h = (chp_u64)CHP_DIST_INF_MM - 1ULL;

    out->hyperfocal_mm = (chp_u32)h;
    out->valid         = 1u;

    if (focus_dist_mm == 0u || focus_dist_mm >= CHP_DIST_INF_MM) {
        out->near_mm       = (chp_u32)h;
        out->far_mm        = CHP_DIST_INF_MM;
        out->total_dof_mm  = CHP_DIST_INF_MM;
        out->is_hyperfocal = 1u;
        return;
    }

    chp_u64 s = (chp_u64)focus_dist_mm;
    if (s <= f) s = f + 1ULL;

    chp_u64 hmf = h - f;
    /* Near = round(s * (H - f) / (H + s - 2*f)) */
    chp_u64 near_den = h + s - (f << 1);
    chp_u64 near_v   = (s * hmf + (near_den >> 1)) / near_den;
    if (near_v > s) near_v = s;
    out->near_mm = (chp_u32)near_v;

    /* Far = (s >= H) ? INF : round(s * (H - f) / (H - s)) */
    if (s >= h) {
        out->far_mm        = CHP_DIST_INF_MM;
        out->total_dof_mm  = CHP_DIST_INF_MM;
        out->is_hyperfocal = 1u;
    } else {
        chp_u64 far_den = h - s;
        chp_u64 far_v   = (s * hmf + (far_den >> 1)) / far_den;
        if (far_v >= (chp_u64)CHP_DIST_INF_MM) {
            out->far_mm        = CHP_DIST_INF_MM;
            out->total_dof_mm  = CHP_DIST_INF_MM;
            out->is_hyperfocal = 1u;
        } else {
            out->far_mm       = (chp_u32)far_v;
            out->total_dof_mm = (far_v >= near_v) ? (chp_u32)(far_v - near_v) : 0u;
        }
    }
}

/* -------------------------------------------------------------------------
 * 3. ARRI / Preston Logarithmic Focus Distance Tape Mapper (0 float, 0 LUT)
 *    Maps [250 mm .. 32000 mm] across 7 log2 octaves into [x0 .. x0+span_w-1].
 * ------------------------------------------------------------------------- */
static chp_u32 chp_log2_q8(chp_u32 v) {
    if (v <= 1u) return 0u;
    chp_u32 msb = 31u - (chp_u32)__builtin_clz(v);
    chp_u32 frac;
    if (msb >= 8u) {
        frac = (v >> (msb - 8u)) & 0xffu;
    } else {
        frac = (v << (8u - msb)) & 0xffu;
    }
    return (msb << 8) | frac;
}

chp_u32 chp_dist_to_tape_x(chp_u32 dist_mm, chp_u32 x0, chp_u32 span_w) {
    if (span_w <= 1u) return x0;
    if (dist_mm >= CHP_DIST_INF_MM || dist_mm >= 32000u) return x0 + span_w - 1u;
    if (dist_mm <= 250u) return x0;
    /* log2(250) in Q8 ~= 7.9658 * 256 = 2039; log2(32000) in Q8 = 14.9658 * 256 = 3831; range = 1792 (7 * 256) */
    chp_u32 l_min = chp_log2_q8(250u);
    chp_u32 l_max = chp_log2_q8(32000u);
    chp_u32 lv    = chp_log2_q8(dist_mm);
    if (lv <= l_min) return x0;
    if (lv >= l_max) return x0 + span_w - 1u;
    chp_u32 num = (lv - l_min) * (span_w - 1u);
    chp_u32 den = l_max - l_min;
    return x0 + (num + (den >> 1)) / den;
}

/* -------------------------------------------------------------------------
 * 4. Zero-ADRP / Zero-.rodata 5x7 Bitmap Font (35 bits packed in u64)
 *    Row 0 = bits [4:0] (bit 4 = leftmost px), ..., Row 6 = bits [34:30].
 * ------------------------------------------------------------------------- */
#define G5(r0,r1,r2,r3,r4,r5,r6) ( \
    ((chp_u64)(r0)) | ((chp_u64)(r1)<<5) | ((chp_u64)(r2)<<10) | \
    ((chp_u64)(r3)<<15) | ((chp_u64)(r4)<<20) | ((chp_u64)(r5)<<25) | ((chp_u64)(r6)<<30))

static chp_u64 chp_glyph_35(char c) {
    if (c >= 'a' && c <= 'z') c = (char)(c - 32);
    if (c >= '0' && c <= '9') {
        if (c == '0') return G5(0x0e,0x11,0x13,0x15,0x19,0x11,0x0e);
        if (c == '1') return G5(0x04,0x0c,0x04,0x04,0x04,0x04,0x0e);
        if (c == '2') return G5(0x0e,0x11,0x01,0x06,0x08,0x10,0x1f);
        if (c == '3') return G5(0x0e,0x11,0x01,0x06,0x01,0x11,0x0e);
        if (c == '4') return G5(0x02,0x06,0x0a,0x12,0x1f,0x02,0x02);
        if (c == '5') return G5(0x1f,0x10,0x1e,0x01,0x01,0x11,0x0e);
        if (c == '6') return G5(0x06,0x08,0x10,0x1e,0x11,0x11,0x0e);
        if (c == '7') return G5(0x1f,0x01,0x02,0x04,0x08,0x08,0x08);
        if (c == '8') return G5(0x0e,0x11,0x11,0x0e,0x11,0x11,0x0e);
        return               G5(0x0e,0x11,0x11,0x0f,0x01,0x02,0x0c);
    }
    if (c == 'A') return G5(0x0e,0x11,0x11,0x1f,0x11,0x11,0x11);
    if (c == 'B') return G5(0x1e,0x11,0x11,0x1e,0x11,0x11,0x1e);
    if (c == 'C') return G5(0x0e,0x11,0x10,0x10,0x10,0x11,0x0e);
    if (c == 'D') return G5(0x1c,0x12,0x11,0x11,0x11,0x12,0x1c);
    if (c == 'E') return G5(0x1f,0x10,0x10,0x1e,0x10,0x10,0x1f);
    if (c == 'F') return G5(0x1f,0x10,0x10,0x1e,0x10,0x10,0x10);
    if (c == 'H') return G5(0x11,0x11,0x11,0x1f,0x11,0x11,0x11);
    if (c == 'I') return G5(0x0e,0x04,0x04,0x04,0x04,0x04,0x0e);
    if (c == 'L') return G5(0x10,0x10,0x10,0x10,0x10,0x10,0x1f);
    if (c == 'M') return G5(0x11,0x1b,0x15,0x15,0x11,0x11,0x11);
    if (c == 'N') return G5(0x11,0x19,0x15,0x13,0x11,0x11,0x11);
    if (c == 'O') return G5(0x0e,0x11,0x11,0x11,0x11,0x11,0x0e);
    if (c == 'P') return G5(0x1e,0x11,0x11,0x1e,0x10,0x10,0x10);
    if (c == 'R') return G5(0x1e,0x11,0x11,0x1e,0x14,0x12,0x11);
    if (c == 'S') return G5(0x0f,0x10,0x10,0x0e,0x01,0x01,0x1e);
    if (c == 'T') return G5(0x1f,0x04,0x04,0x04,0x04,0x04,0x04);
    if (c == 'V') return G5(0x11,0x11,0x11,0x11,0x11,0x0a,0x04);
    if (c == '.') return G5(0x00,0x00,0x00,0x00,0x00,0x0c,0x0c);
    if (c == ':') return G5(0x00,0x0c,0x0c,0x00,0x0c,0x0c,0x00);
    if (c == '-') return G5(0x00,0x00,0x00,0x1f,0x00,0x00,0x00);
    if (c == '+') return G5(0x00,0x04,0x04,0x1f,0x04,0x04,0x00);
    if (c == '/') return G5(0x01,0x02,0x02,0x04,0x08,0x08,0x10);
    if (c == '%') return G5(0x19,0x19,0x02,0x04,0x08,0x13,0x13);
    return 0ULL;
}

/* -------------------------------------------------------------------------
 * 5. Safe Pixel Primitives (Hard y >= 52 Guard, RGBA4444 & ABGR8888)
 *    Colors specified as 0xAARRGGBB (alpha 0..255).
 * ------------------------------------------------------------------------- */
static chp_u32 chp_put_px(const struct chp_canvas *cv, chp_u32 x, chp_u32 y, chp_u32 argb) {
    /* HARD INVARIANT: Never write into Sony top bar (y < 52)! */
    if (y < CHP_SAFE_Y_MIN || x >= cv->width || y >= cv->height) return 0u;
    chp_u32 idx = y * cv->stride_px + x;
    if (cv->fmt == CHP_FMT_RGBA4444) {
        chp_u16 r = (chp_u16)((argb >> 20) & 0xfu);
        chp_u16 g = (chp_u16)((argb >> 12) & 0xfu);
        chp_u16 b = (chp_u16)((argb >> 4)  & 0xfu);
        chp_u16 a = (chp_u16)((argb >> 28) & 0xfu);
        ((chp_u16 *)cv->pixels)[idx] = (chp_u16)((r << 12) | (g << 8) | (b << 4) | a);
    } else {
        chp_u32 a = (argb >> 24) & 0xffu;
        chp_u32 r = (argb >> 16) & 0xffu;
        chp_u32 g = (argb >> 8)  & 0xffu;
        chp_u32 b = (argb)       & 0xffu;
        ((chp_u32 *)cv->pixels)[idx] = (a << 24) | (b << 16) | (g << 8) | r;
    }
    return 1u;
}

static chp_u32 chp_fill_rect(const struct chp_canvas *cv, chp_u32 x, chp_u32 y,
                             chp_u32 w, chp_u32 h, chp_u32 argb) {
    chp_u32 drawn = 0u;
    for (chp_u32 dy = 0u; dy < h; dy++) {
        for (chp_u32 dx = 0u; dx < w; dx++) {
            drawn += chp_put_px(cv, x + dx, y + dy, argb);
        }
    }
    return drawn;
}

static chp_u32 chp_draw_char(const struct chp_canvas *cv, chp_u32 x, chp_u32 y,
                             char c, chp_u32 fg) {
    chp_u64 g = chp_glyph_35(c);
    chp_u32 drawn = 0u;
    for (chp_u32 r = 0u; r < 7u; r++) {
        chp_u32 row = (chp_u32)((g >> (r * 5u)) & 0x1fu);
        for (chp_u32 col = 0u; col < 5u; col++) {
            if ((row >> (4u - col)) & 1u) {
                drawn += chp_put_px(cv, x + col, y + r, fg);
            }
        }
    }
    return drawn;
}

/* Stack-local string builder helpers (0 libc, 0 .rodata string literals!) */
static chp_u32 sb_ch(char *b, chp_u32 p, chp_u32 cap, char c) {
    if (p + 1u < cap) b[p++] = c;
    return p;
}

static chp_u32 sb_u32(char *b, chp_u32 p, chp_u32 cap, chp_u32 v) {
    char tmp[12];
    chp_u32 n = 0u;
    if (v == 0u) return sb_ch(b, p, cap, '0');
    while (v > 0u && n < 12u) {
        tmp[n++] = (char)('0' + (v % 10u));
        v /= 10u;
    }
    while (n > 0u) p = sb_ch(b, p, cap, tmp[--n]);
    return p;
}

static chp_u32 sb_dist_m(char *b, chp_u32 p, chp_u32 cap, chp_u32 mm) {
    if (mm >= CHP_DIST_INF_MM) {
        p = sb_ch(b, p, cap, 'I');
        p = sb_ch(b, p, cap, 'N');
        p = sb_ch(b, p, cap, 'F');
        return p;
    }
    if (mm >= 10000u) {
        chp_u32 d10 = (mm + 50u) / 100u; /* tenths of meter */
        p = sb_u32(b, p, cap, d10 / 10u);
        p = sb_ch(b, p, cap, '.');
        p = sb_ch(b, p, cap, (char)('0' + (d10 % 10u)));
    } else {
        chp_u32 cm = (mm + 5u) / 10u;    /* hundredths of meter */
        p = sb_u32(b, p, cap, cm / 100u);
        p = sb_ch(b, p, cap, '.');
        p = sb_ch(b, p, cap, (char)('0' + ((cm / 10u) % 10u)));
        p = sb_ch(b, p, cap, (char)('0' + (cm % 10u)));
    }
    return sb_ch(b, p, cap, 'M');
}

static chp_u32 chp_draw_buf(const struct chp_canvas *cv, chp_u32 x, chp_u32 y,
                            const char *buf, chp_u32 len, chp_u32 fg) {
    chp_u32 drawn = 0u;
    for (chp_u32 i = 0u; i < len; i++) {
        drawn += chp_draw_char(cv, x + i * 6u, y, buf[i], fg);
    }
    return drawn;
}

/* -------------------------------------------------------------------------
 * 6. Cinema Telemetry Pro Micro-HUD Renderer (y = 56..96, strictly >= 52)
 * ------------------------------------------------------------------------- */
chp_u32 chp_render_hud(const struct chp_canvas *cv, const struct chp_telemetry *t,
                       const struct chp_dof_result *dof_opt) {
    if (!cv || !cv->pixels || !t || cv->width < 320u || cv->height < 120u) return 0u;
    if (!chp_should_render(t)) return 0u;

    struct chp_dof_result local_dof;
    const struct chp_dof_result *dof = dof_opt;
    if (!dof) {
        chp_u32 coc = t->apsc_mode ? CHP_COC_APSC_UM : CHP_COC_FF_UM;
        chp_calc_dof(t->focal_mm, t->aperture_x10, t->focus_dist_mm, coc, &local_dof);
        dof = &local_dof;
    }

    const chp_u32 COL_BG     = 0xaa0c1016u;
    const chp_u32 COL_WHITE  = 0xfff4f7fau;
    const chp_u32 COL_CYAN   = 0xff38d9f5u;
    const chp_u32 COL_GREEN  = 0xff46e088u;
    const chp_u32 COL_AMBER  = 0xfff5b82eu;
    const chp_u32 COL_RED    = 0xfff04848u;
    const chp_u32 COL_MUTED  = 0xff788898u;
    const chp_u32 COL_TRACK  = 0xff283240u;

    chp_u32 drawn = 0u;
    chp_u32 bx = 8u;
    chp_u32 by = 56u; /* strictly >= CHP_SAFE_Y_MIN (52) */
    chp_u32 bw = cv->width - 16u;
    chp_u32 bh = 38u; /* y = 56..93 */

    /* Translucent dark cinema slate backing */
    drawn += chp_fill_rect(cv, bx, by, bw, bh, COL_BG);
    /* Top hairline accent */
    drawn += chp_fill_rect(cv, bx, by, bw, 1u, COL_TRACK);

    /* --- ROW 1 (y = 60..66): Left = Lens + DoF + Hyperfocal --- */
    char s[64];
    chp_u32 n = 0u;
    if (t->focal_mm > 0u) {
        n = sb_u32(s, n, sizeof(s), t->focal_mm);
        n = sb_ch(s, n, sizeof(s), 'M'); n = sb_ch(s, n, sizeof(s), 'M');
    } else {
        n = sb_ch(s, n, sizeof(s), '-'); n = sb_ch(s, n, sizeof(s), '-');
    }
    n = sb_ch(s, n, sizeof(s), ' ');
    if (t->aperture_x10 > 0u) {
        n = sb_ch(s, n, sizeof(s), 'F');
        n = sb_u32(s, n, sizeof(s), (chp_u32)(t->aperture_x10 / 10u));
        n = sb_ch(s, n, sizeof(s), '.');
        n = sb_ch(s, n, sizeof(s), (char)('0' + (t->aperture_x10 % 10u)));
    }
    if (dof->valid) {
        n = sb_ch(s, n, sizeof(s), ' ');
        n = sb_ch(s, n, sizeof(s), 'D'); n = sb_ch(s, n, sizeof(s), 'O'); n = sb_ch(s, n, sizeof(s), 'F');
        n = sb_ch(s, n, sizeof(s), ' ');
        n = sb_dist_m(s, n, sizeof(s), dof->near_mm);
        n = sb_ch(s, n, sizeof(s), '-');
        n = sb_dist_m(s, n, sizeof(s), dof->far_mm);
        n = sb_ch(s, n, sizeof(s), ' ');
        n = sb_ch(s, n, sizeof(s), 'H'); n = sb_ch(s, n, sizeof(s), ':');
        n = sb_dist_m(s, n, sizeof(s), dof->hyperfocal_mm);
    }
    drawn += chp_draw_buf(cv, bx + 6u, by + 4u, s, n, COL_WHITE);

    /* --- ROW 1 Right: Thermal + Battery + Digital Level --- */
    chp_u32 rx = bx + bw - 6u;

    /* Digital level pitch/roll (rightmost) */
    chp_u32 ln = 0u;
    ln = sb_ch(s, ln, sizeof(s), 'P'); ln = sb_ch(s, ln, sizeof(s), ':');
    if (t->pitch_deg < 0) { ln = sb_ch(s, ln, sizeof(s), '-'); ln = sb_u32(s, ln, sizeof(s), (chp_u32)(-t->pitch_deg)); }
    else                  { ln = sb_ch(s, ln, sizeof(s), '+'); ln = sb_u32(s, ln, sizeof(s), (chp_u32)(t->pitch_deg)); }
    ln = sb_ch(s, ln, sizeof(s), ' ');
    ln = sb_ch(s, ln, sizeof(s), 'R'); ln = sb_ch(s, ln, sizeof(s), ':');
    if (t->roll_deg < 0)  { ln = sb_ch(s, ln, sizeof(s), '-'); ln = sb_u32(s, ln, sizeof(s), (chp_u32)(-t->roll_deg)); }
    else                  { ln = sb_ch(s, ln, sizeof(s), '+'); ln = sb_u32(s, ln, sizeof(s), (chp_u32)(t->roll_deg)); }
    chp_u32 lvl_w = ln * 6u;
    if (rx > bx + 160u + lvl_w) {
        rx -= lvl_w;
        int flat = (t->pitch_deg >= -1 && t->pitch_deg <= 1 && t->roll_deg >= -1 && t->roll_deg <= 1);
        drawn += chp_draw_buf(cv, rx, by + 4u, s, ln, flat ? COL_GREEN : COL_MUTED);
        rx -= 10u;
    }

    /* Battery voltage (mV -> X.XXV) + % */
    chp_u32 bn = 0u;
    if (t->batt_mv > 0u) {
        chp_u32 cV = (t->batt_mv + 5u) / 10u;
        bn = sb_u32(s, bn, sizeof(s), cV / 100u);
        bn = sb_ch(s, bn, sizeof(s), '.');
        bn = sb_ch(s, bn, sizeof(s), (char)('0' + ((cV / 10u) % 10u)));
        bn = sb_ch(s, bn, sizeof(s), (char)('0' + (cV % 10u)));
        bn = sb_ch(s, bn, sizeof(s), 'V');
    }
    if (t->batt_pct >= 0 && t->batt_pct <= 100) {
        if (bn > 0u) bn = sb_ch(s, bn, sizeof(s), ' ');
        bn = sb_u32(s, bn, sizeof(s), (chp_u32)t->batt_pct);
        bn = sb_ch(s, bn, sizeof(s), '%');
    }
    if (bn > 0u && rx > bx + 150u + bn * 6u) {
        rx -= bn * 6u;
        chp_u32 bcol = COL_GREEN;
        if ((t->batt_pct >= 0 && t->batt_pct <= 15) || (t->batt_mv > 0u && t->batt_mv < 6800u)) bcol = COL_RED;
        else if ((t->batt_pct >= 0 && t->batt_pct <= 30) || (t->batt_mv > 0u && t->batt_mv < 7200u)) bcol = COL_AMBER;
        drawn += chp_draw_buf(cv, rx, by + 4u, s, bn, bcol);
        rx -= 10u;
    }

    /* Thermal pill (max of Imager & BIONZ XR board temp) */
    chp_s32 hot = -1000;
    if (t->imager_temp_c != CHP_TEMP_INVALID && t->imager_temp_c > hot) hot = t->imager_temp_c;
    if (t->board_temp_c  != CHP_TEMP_INVALID && t->board_temp_c  > hot) hot = t->board_temp_c;
    if (hot > -1000) {
        chp_u32 tn = 0u;
        tn = sb_ch(s, tn, sizeof(s), 'T'); tn = sb_ch(s, tn, sizeof(s), ':');
        if (hot < 0) { tn = sb_ch(s, tn, sizeof(s), '-'); tn = sb_u32(s, tn, sizeof(s), (chp_u32)(-hot)); }
        else         { tn = sb_u32(s, tn, sizeof(s), (chp_u32)hot); }
        tn = sb_ch(s, tn, sizeof(s), 'C');
        if (rx > bx + 150u + tn * 6u) {
            rx -= tn * 6u;
            chp_u32 tcol = COL_GREEN;
            if (t->temp_warn_box || hot >= 63) tcol = COL_RED;
            else if (hot >= 50)                tcol = COL_AMBER;
            drawn += chp_draw_buf(cv, rx, by + 4u, s, tn, tcol);
        }
    }

    /* --- ROW 2 (y = 72..90): ARRI / Preston Logarithmic Focus Distance Tape --- */
    chp_u32 tx = bx + 8u;
    chp_u32 tw = bw - 16u;
    chp_u32 ty = by + 18u; /* y = 74 */

    /* Base tape rail */
    drawn += chp_fill_rect(cv, tx, ty + 4u, tw, 4u, COL_TRACK);

    /* Logarithmic tick marks: 0.3m, 0.5m, 1m, 2m, 4m, 8m, 16m, INF */
    chp_u32 tick_mm = 250u;
    for (chp_u32 k = 0u; k < 8u; k++) {
        chp_u32 px = (k == 7u) ? (tx + tw - 1u) : chp_dist_to_tape_x(tick_mm, tx, tw);
        drawn += chp_fill_rect(cv, px, ty + 1u, 1u, 10u, COL_MUTED);
        tick_mm <<= 1;
    }

    if (dof->valid) {
        /* Near-to-Far DoF sharp focus band (cyan/green) */
        chp_u32 nx = chp_dist_to_tape_x(dof->near_mm, tx, tw);
        chp_u32 fx = chp_dist_to_tape_x(dof->far_mm,  tx, tw);
        if (fx < nx) fx = nx;
        drawn += chp_fill_rect(cv, nx, ty + 3u, (fx - nx) + 1u, 6u,
                               dof->is_hyperfocal ? COL_GREEN : COL_CYAN);

        /* Amber Hyperfocal marker tick */
        chp_u32 hx = chp_dist_to_tape_x(dof->hyperfocal_mm, tx, tw);
        drawn += chp_fill_rect(cv, hx, ty, 2u, 12u, COL_AMBER);
    }

    /* Crisp white live focus-plane caret */
    chp_u32 sx = chp_dist_to_tape_x(t->focus_dist_mm, tx, tw);
    drawn += chp_fill_rect(cv, (sx > tx) ? (sx - 1u) : tx, ty - 1u, 3u, 14u, COL_WHITE);

    return drawn;
}
