/*
 * nd_acutance_core.c — Wave 32 Smart ND Filter Advisor & Local Acutance Micro-Sharpness Gauge
 * Target: Sony ILCE-7CM2 (a7C II, Firmware Ver. 2.01) — ARMv8.0-A Cortex-A53
 *
 * Pure freestanding integer / fixed-point C11:
 *   - 0 floating-point, 0 SIMD/NEON, 0 libc, 0 libm, 0 malloc, 0 ADRP, 0 LSE, 0 NVRAM
 *   - Exact fixed-point log2/pow2 optical ND density & residual aperture math
 *   - Fast integer Sobel+Laplacian variance-normalized micro-contrast focus acutance
 *     with decaying Peak-Hold state machine & single-pass Porter-Duff UNDER RGBA4444 HUD
 */
#include "nd_acutance_core.h"

/* =========================================================================
 * 1. Exact Fixed-Point Log2 (Q12) & Pow2 (Q14) Lookup Tables (0 FP!)
 * ========================================================================= */
/* round(4096 * log2(1 + i/32)) for i = 0..32 */
static const na_u16 k_na_log2_q12[33] = {
       0u,  182u,  358u,  530u,  696u,  858u, 1016u, 1169u,
    1319u, 1465u, 1607u, 1746u, 1882u, 2015u, 2145u, 2272u,
    2396u, 2518u, 2637u, 2754u, 2869u, 2982u, 3092u, 3200u,
    3307u, 3412u, 3514u, 3615u, 3715u, 3812u, 3908u, 4003u,
    4096u
};

/* round(16384 * 2^(i/16)) for i = 0..16 */
static const na_u16 k_na_pow2_q14[17] = {
    16384u, 17109u, 17867u, 18658u, 19484u, 20347u, 21247u, 22188u,
    23170u, 24196u, 25268u, 26386u, 27554u, 28774u, 30048u, 31379u,
    32768u
};

/* Pure integer log2(v) in Q12 for v >= 1 (error < 0.0003 EV). */
static na_u32 na_log2_q12(na_u32 v) {
    if (v <= 1u) return 0u;
    na_u32 msb = 31u - (na_u32)__builtin_clz(v);
    na_u32 mant15;
    if (msb >= 15u) {
        mant15 = (v >> (msb - 15u)) & 0x7FFFu;
    } else {
        mant15 = (v << (15u - msb)) & 0x7FFFu;
    }
    na_u32 idx = mant15 >> 10u;   /* 0..31 */
    na_u32 sub = mant15 & 0x3FFu; /* 0..1023 */
    na_u32 y0  = (na_u32)k_na_log2_q12[idx];
    na_u32 y1  = (na_u32)k_na_log2_q12[idx + 1u];
    na_u32 frac = y0 + (((y1 - y0) * sub + 512u) >> 10u);
    return (msb << 12u) | frac;
}

/* Compute round(base_fstop_x10 * 2^(residual_ev_x10 / 20.0)) in pure integer fixed-point. */
static na_u16 na_scale_fstop_by_ev(na_u16 base_fstop_x10, na_i32 residual_ev_x10) {
    if (base_fstop_x10 == 0u) return 0u;
    if (residual_ev_x10 == 0) return base_fstop_x10;
    if (residual_ev_x10 >  120) residual_ev_x10 =  120;
    if (residual_ev_x10 < -120) residual_ev_x10 = -120;

    /* Exponent in Q12: exp_q12 = round(residual_ev_x10 * 4096 / 20) */
    na_i32 num = residual_ev_x10 * 4096;
    na_i32 exp_q12 = (num >= 0) ? ((num + 10) / 20) : ((num - 10) / 20);

    /* Arithmetic floor integer part ip, fractional part fp in [0..4095] */
    na_i32 ip = exp_q12 >> 12;
    if (exp_q12 < 0 && (exp_q12 & 0xFFF) != 0) {
        /* Guard against non-flooring shift on exotic compilers */
        ip = -(((-exp_q12) + 4095) >> 12);
    }
    na_u32 fp  = (na_u32)(exp_q12 - (ip * 4096));
    na_u32 idx = fp >> 8u;   /* 0..15 */
    na_u32 sub = fp & 0xFFu; /* 0..255 */
    na_u32 p0  = (na_u32)k_na_pow2_q14[idx];
    na_u32 p1  = (na_u32)k_na_pow2_q14[idx + 1u];
    na_u32 mul_q14 = p0 + (((p1 - p0) * sub + 128u) >> 8u);

    na_u64 prod = (na_u64)base_fstop_x10 * (na_u64)mul_q14;
    na_u64 out_v;
    if (ip >= 0) {
        na_u32 sh = (na_u32)ip;
        if (sh > 10u) sh = 10u;
        out_v = ((prod << sh) + 8192ULL) >> 14u;
    } else {
        na_u32 sh = (na_u32)(-ip);
        if (sh > 10u) sh = 10u;
        na_u32 tot_sh = 14u + sh;
        out_v = (prod + (1ULL << (tot_sh - 1u))) >> tot_sh;
    }
    if (out_v < 7ULL)   out_v = 7ULL;
    if (out_v > 640ULL) out_v = 640ULL;
    return (na_u16)out_v;
}

/* =========================================================================
 * 2. Freestanding String Formatting Helpers (0 libc)
 * ========================================================================= */
static na_u32 na_append_ch(char *dst, na_u32 pos, na_u32 cap, char c) {
    if (pos + 1u < cap) {
        dst[pos++] = c;
        dst[pos]   = '\0';
    }
    return pos;
}

static na_u32 na_append_str(char *dst, na_u32 pos, na_u32 cap, const char *s) {
    if (!s) return pos;
    while (*s && pos + 1u < cap) {
        dst[pos++] = *s++;
    }
    if (cap > 0u) dst[pos] = '\0';
    return pos;
}

static na_u32 na_append_u32(char *dst, na_u32 pos, na_u32 cap, na_u32 v) {
    char tmp[12];
    na_u32 n = 0u;
    if (v == 0u) return na_append_ch(dst, pos, cap, '0');
    while (v > 0u && n < 10u) {
        tmp[n++] = (char)('0' + (v % 10u));
        v /= 10u;
    }
    while (n > 0u) pos = na_append_ch(dst, pos, cap, tmp[--n]);
    return pos;
}

static na_u32 na_append_x10(char *dst, na_u32 pos, na_u32 cap, na_i32 v_x10, int force_sign) {
    na_u32 mag;
    if (v_x10 < 0) {
        pos = na_append_ch(dst, pos, cap, '-');
        mag = (na_u32)(-(v_x10 + 1)) + 1u;
    } else {
        if (force_sign) pos = na_append_ch(dst, pos, cap, '+');
        mag = (na_u32)v_x10;
    }
    pos = na_append_u32(dst, pos, cap, mag / 10u);
    pos = na_append_ch(dst, pos, cap, '.');
    pos = na_append_ch(dst, pos, cap, (char)('0' + (mag % 10u)));
    return pos;
}

/* =========================================================================
 * 3. Smart ND Filter Advisor Implementation
 * ========================================================================= */
int nd_advisor_compute(const nd_advisor_input_t *in, nd_advisor_result_t *out) {
    if (!out) return 0;
    {
        volatile na_u8 *zp = (volatile na_u8 *)out;
        for (na_u32 i = 0u; i < (na_u32)sizeof(*out); i++) zp[i] = 0u;
    }
    if (!in || in->cur_fstop_x10 < 7u || in->cur_fstop_x10 > 640u ||
        in->target_fstop_x10 < 7u || in->target_fstop_x10 > 640u) {
        (void)na_append_str(out->nd_label, 0u, sizeof(out->nd_label), "NO ND");
        (void)na_append_str(out->hud_str, 0u, sizeof(out->hud_str), "ND ADVISOR IDLE");
        return 0;
    }

    /* 1. Stops gained by opening/closing aperture from cur_fstop -> target_fstop:
     *    dEV_iris = 2 * log2(cur_fstop / target_fstop) */
    na_i32 log_cur = (na_i32)na_log2_q12((na_u32)in->cur_fstop_x10);
    na_i32 log_tgt = (na_i32)na_log2_q12((na_u32)in->target_fstop_x10);
    na_i32 dev_q12 = 2 * (log_cur - log_tgt);

    /* 2. Stops gained by returning shutter to 180-deg lock (1 / (2 * fps)) */
    na_u16 tgt_shut_x10 = 0u;
    if (in->shutter_180_lock && in->fps_x10 >= 100u && in->fps_x10 <= 2400u) {
        tgt_shut_x10 = (na_u16)(in->fps_x10 * 2u); /* e.g. 240 -> 480 (1/48.0 s) */
        if (in->cur_shutter_den_x10 >= 10u && in->cur_shutter_den_x10 <= 80000u) {
            na_i32 log_sc = (na_i32)na_log2_q12(in->cur_shutter_den_x10);
            na_i32 log_st = (na_i32)na_log2_q12((na_u32)tgt_shut_x10);
            dev_q12 += (log_sc - log_st);
        }
    }

    na_i32 delta_x10 = (dev_q12 >= 0) ? ((dev_q12 * 10 + 2048) >> 12)
                                      : -((((-dev_q12) * 10) + 2048) >> 12);
    na_i32 req_x10 = in->ev_over_x10 + delta_x10;

    /* 3. Select exact optical ND density from standard cinema fixed-ND kit:
     *    { 0=NO ND, 1=ND2, 2=ND4, 3=ND8, 4=ND16, 5=ND32, 6=ND64, 7=ND128, 10=ND1000 } */
    na_u32 nd_factor = 1u;
    na_u32 nd_stops  = 0u;
    na_u32 nd_od_x10 = 0u;
    const char *lbl  = "NO ND";

    if (req_x10 <= 5) {
        nd_factor = 1u;    nd_stops = 0u;  nd_od_x10 = 0u;  lbl = "NO ND";
    } else if (req_x10 <= 14) {
        nd_factor = 2u;    nd_stops = 1u;  nd_od_x10 = 3u;  lbl = "ND2 (1-STOP)";
    } else if (req_x10 <= 24) {
        nd_factor = 4u;    nd_stops = 2u;  nd_od_x10 = 6u;  lbl = "ND4 (2-STOP)";
    } else if (req_x10 <= 34) {
        nd_factor = 8u;    nd_stops = 3u;  nd_od_x10 = 9u;  lbl = "ND8 (3-STOP)";
    } else if (req_x10 <= 44) {
        nd_factor = 16u;   nd_stops = 4u;  nd_od_x10 = 12u; lbl = "ND16 (4-STOP)";
    } else if (req_x10 <= 54) {
        nd_factor = 32u;   nd_stops = 5u;  nd_od_x10 = 15u; lbl = "ND32 (5-STOP)";
    } else if (req_x10 <= 64) {
        nd_factor = 64u;   nd_stops = 6u;  nd_od_x10 = 18u; lbl = "ND64 (6-STOP)";
    } else if (req_x10 <= 84) {
        nd_factor = 128u;  nd_stops = 7u;  nd_od_x10 = 21u; lbl = "ND128 (7-STOP)";
    } else {
        nd_factor = 1000u; nd_stops = 10u; nd_od_x10 = 30u; lbl = "ND1000 (10-STOP)";
    }

    na_i32 res_ev_x10 = req_x10 - (na_i32)(nd_stops * 10u);
    na_u16 res_fstop  = na_scale_fstop_by_ev(in->target_fstop_x10, res_ev_x10);

    out->valid              = 1u;
    out->nd_factor          = nd_factor;
    out->nd_stops           = nd_stops;
    out->nd_od_x10          = nd_od_x10;
    out->total_ev_req_x10   = req_x10;
    out->residual_ev_x10    = res_ev_x10;
    out->residual_fstop_x10 = res_fstop;
    out->target_shutter_x10 = tgt_shut_x10;
    (void)na_append_str(out->nd_label, 0u, sizeof(out->nd_label), lbl);

    /* 4. Zero-clutter 1-line HUD string: e.g. "ND16 (4-STOP)  F/1.5 (+0.2EV)  1/48" */
    na_u32 p = 0u;
    p = na_append_str(out->hud_str, p, sizeof(out->hud_str), lbl);
    p = na_append_str(out->hud_str, p, sizeof(out->hud_str), "  F/");
    p = na_append_x10(out->hud_str, p, sizeof(out->hud_str), (na_i32)res_fstop, 0);
    p = na_append_str(out->hud_str, p, sizeof(out->hud_str), " (");
    p = na_append_x10(out->hud_str, p, sizeof(out->hud_str), res_ev_x10, 1);
    p = na_append_str(out->hud_str, p, sizeof(out->hud_str), "EV)");
    if (tgt_shut_x10 > 0u) {
        p = na_append_str(out->hud_str, p, sizeof(out->hud_str), " 1/");
        p = na_append_u32(out->hud_str, p, sizeof(out->hud_str), (na_u32)(tgt_shut_x10 + 5u) / 10u);
    }
    (void)p;
    return 1;
}

/* =========================================================================
 * 4. Local Acutance / Micro-Contrast Peak Bar (Critical f/1.2 Manual Focus)
 * ========================================================================= */
void acutance_tracker_init(acutance_tracker_t *tr) {
    if (!tr) return;
    tr->peak_raw            = 0u;
    tr->peak_hold_pct       = 0u;
    tr->hold_counter        = 0u;
    tr->hold_frames         = 20u;  /* ~0.67s hold @ 30fps before decaying */
    tr->decay_step_pct      = 2u;   /* Smooth 2%/frame peak-hold decay */
    tr->peak_decay_permille = 994u; /* Gentle 0.6%/frame peak ceiling decay */
    tr->frames_seen         = 0u;
}

int acutance_measure_uyvy_frame(
    const na_u8 *uyvy_frame,
    na_u32 src_w,
    na_u32 src_h,
    na_u32 row_stride_bytes,
    const acutance_roi_t *roi_opt,
    acutance_tracker_t *tracker,
    acutance_sample_t *out)
{
    if (!out) return 0;
    {
        volatile na_u8 *zp = (volatile na_u8 *)out;
        for (na_u32 i = 0u; i < (na_u32)sizeof(*out); i++) zp[i] = 0u;
    }
    if (!uyvy_frame || src_w < 16u || src_h < 16u || row_stride_bytes < src_w * 2u) {
        (void)na_append_str(out->hud_str, 0u, sizeof(out->hud_str), "FOCUS BOX INVALID");
        return 0;
    }

    /* Resolve ROI: default centered 64x64 focus box, safely clamped inside frame */
    na_u32 rw = (roi_opt && roi_opt->roi_w >= 8u) ? roi_opt->roi_w : ACUTANCE_DEFAULT_BOX_W;
    na_u32 rh = (roi_opt && roi_opt->roi_h >= 8u) ? roi_opt->roi_h : ACUTANCE_DEFAULT_BOX_H;
    if (rw > src_w - 2u) rw = src_w - 2u;
    if (rh > src_h - 2u) rh = src_h - 2u;

    na_u32 rx = (roi_opt && roi_opt->roi_w >= 8u) ? roi_opt->roi_x : ((src_w - rw) / 2u);
    na_u32 ry = (roi_opt && roi_opt->roi_h >= 8u) ? roi_opt->roi_y : ((src_h - rh) / 2u);
    if (rx + rw > src_w) rx = src_w - rw;
    if (ry + rh > src_h) ry = src_h - rh;

    out->roi_x = rx;
    out->roi_y = ry;
    out->roi_w = rw;
    out->roi_h = rh;

    /* Single-pass integer 3x3 Sobel + 4-connected Laplacian energy & local luma variance */
    na_u64 sum_edge = 0ULL;
    na_u64 sum_y    = 0ULL;
    na_u64 sum_y2   = 0ULL;
    na_u64 cnt      = 0ULL;

    na_u32 y_start = (ry < 1u) ? 1u : ry;
    na_u32 y_end   = ry + rh;
    if (y_end > src_h - 1u) y_end = src_h - 1u;
    na_u32 x_start = (rx < 1u) ? 1u : rx;
    na_u32 x_end   = rx + rw;
    if (x_end > src_w - 1u) x_end = src_w - 1u;

    for (na_u32 y = y_start; y < y_end; y++) {
        const na_u8 *r0 = uyvy_frame + (na_u64)(y - 1u) * (na_u64)row_stride_bytes;
        const na_u8 *r1 = uyvy_frame + (na_u64)(y)      * (na_u64)row_stride_bytes;
        const na_u8 *r2 = uyvy_frame + (na_u64)(y + 1u) * (na_u64)row_stride_bytes;

        for (na_u32 x = x_start; x < x_end; x++) {
            na_u32 xm = ((x - 1u) << 1u) + 1u;
            na_u32 xc = ((x)      << 1u) + 1u;
            na_u32 xp = ((x + 1u) << 1u) + 1u;

            na_i32 p00 = (na_i32)r0[xm], p01 = (na_i32)r0[xc], p02 = (na_i32)r0[xp];
            na_i32 p10 = (na_i32)r1[xm], p11 = (na_i32)r1[xc], p12 = (na_i32)r1[xp];
            na_i32 p20 = (na_i32)r2[xm], p21 = (na_i32)r2[xc], p22 = (na_i32)r2[xp];

            na_i32 gx  = (p02 + (p12 << 1) + p22) - (p00 + (p10 << 1) + p20);
            na_i32 gy  = (p20 + (p21 << 1) + p22) - (p00 + (p01 << 1) + p02);
            na_i32 lap = (p11 << 2) - p01 - p21 - p10 - p12;

            na_u64 e_sobel = (na_u64)((na_i64)gx * (na_i64)gx + (na_i64)gy * (na_i64)gy);
            na_u64 e_lap   = (na_u64)((na_i64)lap * (na_i64)lap);
            sum_edge += e_lap + (e_sobel >> 4u);
            sum_y    += (na_u64)p11;
            sum_y2   += (na_u64)((na_u32)p11 * (na_u32)p11);
            cnt++;
        }
    }

    if (cnt < 16ULL) {
        (void)na_append_str(out->hud_str, 0u, sizeof(out->hud_str), "FOCUS BOX TOO SMALL");
        return 0;
    }

    na_u64 var_num   = (cnt * sum_y2 >= sum_y * sum_y) ? (cnt * sum_y2 - sum_y * sum_y) : 0ULL;
    na_u64 cnt2      = cnt * cnt;
    na_u64 var_q8    = (var_num << 8u) / cnt2;
    na_u64 var_luma  = var_q8 >> 8u;
    na_u64 edge_mean = sum_edge / cnt;

    /* Variance-normalized acutance in Q8 with noise floor +64 (8-code std-dev floor) */
    na_u64 denom_norm = cnt * (var_luma + 64ULL);
    na_u64 raw_acu    = (denom_norm > 0ULL) ? ((sum_edge << 8u) / denom_norm) : 0ULL;
    if (raw_acu > 0xFFFFFFFFULL) raw_acu = 0xFFFFFFFFULL;

    out->raw_acutance     = (na_u32)raw_acu;
    out->edge_energy_mean = (na_u32)((edge_mean > 0xFFFFFFFFULL) ? 0xFFFFFFFFULL : edge_mean);
    out->luma_var_q8      = (na_u32)((var_q8    > 0xFFFFFFFFULL) ? 0xFFFFFFFFULL : var_q8);

    /* Reject dead-flat / lens-cap ROI (variance < 2.0 luma^2) */
    if (var_q8 < 512ULL || raw_acu < 8ULL) {
        out->valid = 0u;
        out->cur_pct = 0u;
        out->peak_hold_pct = tracker ? tracker->peak_hold_pct : 0u;
        out->peak_raw = tracker ? tracker->peak_raw : 0u;
        (void)na_append_str(out->hud_str, 0u, sizeof(out->hud_str), "FOCUS BOX LOW CONTRAST");
        return 1;
    }

    out->valid = 1u;

    /* Update decaying Peak-Hold tracker */
    na_u32 cur_pct  = 100u;
    na_u32 hold_pct = 100u;
    na_u32 pk_raw   = (na_u32)raw_acu;

    if (tracker) {
        if (tracker->hold_frames == 0u) acutance_tracker_init(tracker);
        tracker->frames_seen++;

        if ((na_u32)raw_acu >= tracker->peak_raw) {
            tracker->peak_raw      = (na_u32)raw_acu;
            tracker->peak_hold_pct = 100u;
            tracker->hold_counter  = tracker->hold_frames;
        } else if (tracker->hold_counter > 0u) {
            tracker->hold_counter--;
        } else {
            /* Gentle peak ceiling decay after hold expires so re-framing recovers cleanly */
            na_u64 decayed = ((na_u64)tracker->peak_raw * (na_u64)tracker->peak_decay_permille) / 1000ULL;
            if (decayed < raw_acu) decayed = raw_acu;
            tracker->peak_raw = (na_u32)decayed;
            if (tracker->peak_hold_pct > tracker->decay_step_pct) {
                tracker->peak_hold_pct -= tracker->decay_step_pct;
            } else {
                tracker->peak_hold_pct = 0u;
            }
        }

        pk_raw = tracker->peak_raw;
        if (pk_raw > 0u) {
            cur_pct = (na_u32)(((na_u64)raw_acu * 100ULL + ((na_u64)pk_raw >> 1u)) / (na_u64)pk_raw);
            if (cur_pct > 100u) cur_pct = 100u;
        }
        if (tracker->peak_hold_pct < cur_pct) {
            tracker->peak_hold_pct = cur_pct;
        }
        hold_pct = tracker->peak_hold_pct;
    }

    out->cur_pct       = cur_pct;
    out->peak_hold_pct = hold_pct;
    out->peak_raw      = pk_raw;
    out->at_peak       = (cur_pct >= ACUTANCE_PEAK_LOCK_PCT) ? 1u : 0u;

    /* Format crisp focus gauge label */
    na_u32 p = 0u;
    if (out->at_peak) {
        p = na_append_str(out->hud_str, p, sizeof(out->hud_str), "FOCUS PEAK ");
        p = na_append_u32(out->hud_str, p, sizeof(out->hud_str), cur_pct);
        p = na_append_ch(out->hud_str, p, sizeof(out->hud_str), '%');
    } else {
        p = na_append_str(out->hud_str, p, sizeof(out->hud_str), "ACUTANCE ");
        p = na_append_u32(out->hud_str, p, sizeof(out->hud_str), cur_pct);
        p = na_append_str(out->hud_str, p, sizeof(out->hud_str), "% (PK ");
        p = na_append_u32(out->hud_str, p, sizeof(out->hud_str), hold_pct);
        p = na_append_str(out->hud_str, p, sizeof(out->hud_str), "%)");
    }
    (void)p;
    return 1;
}

/* =========================================================================
 * 5. Compact 5x7 Font & Single-Pass Porter-Duff UNDER RGBA4444 HUD Renderer
 *    Strictly clamped to y = 48..431 (0 px Sony bar overlap!)
 * ========================================================================= */
#define NA_G5(r0,r1,r2,r3,r4,r5,r6) ( \
    ((na_u64)(r0)) | ((na_u64)(r1)<<5u) | ((na_u64)(r2)<<10u) | \
    ((na_u64)(r3)<<15u) | ((na_u64)(r4)<<20u) | ((na_u64)(r5)<<25u) | ((na_u64)(r6)<<30u))

static na_u64 na_glyph_35(na_u8 ch) {
    if (ch >= (na_u8)'a' && ch <= (na_u8)'z') ch = (na_u8)(ch - 32u);
    switch (ch) {
        case '0': return NA_G5(0x0E,0x11,0x13,0x15,0x19,0x11,0x0E);
        case '1': return NA_G5(0x04,0x0C,0x04,0x04,0x04,0x04,0x0E);
        case '2': return NA_G5(0x0E,0x11,0x01,0x06,0x08,0x10,0x1F);
        case '3': return NA_G5(0x0E,0x11,0x01,0x06,0x01,0x11,0x0E);
        case '4': return NA_G5(0x02,0x06,0x0A,0x12,0x1F,0x02,0x02);
        case '5': return NA_G5(0x1F,0x10,0x1E,0x01,0x01,0x11,0x0E);
        case '6': return NA_G5(0x06,0x08,0x10,0x1E,0x11,0x11,0x0E);
        case '7': return NA_G5(0x1F,0x01,0x02,0x04,0x08,0x08,0x08);
        case '8': return NA_G5(0x0E,0x11,0x11,0x0E,0x11,0x11,0x0E);
        case '9': return NA_G5(0x0E,0x11,0x11,0x0F,0x01,0x02,0x0C);
        case 'A': return NA_G5(0x0E,0x11,0x11,0x1F,0x11,0x11,0x11);
        case 'B': return NA_G5(0x1E,0x11,0x11,0x1E,0x11,0x11,0x1E);
        case 'C': return NA_G5(0x0E,0x11,0x10,0x10,0x10,0x11,0x0E);
        case 'D': return NA_G5(0x1E,0x11,0x11,0x11,0x11,0x11,0x1E);
        case 'E': return NA_G5(0x1F,0x10,0x10,0x1E,0x10,0x10,0x1F);
        case 'F': return NA_G5(0x1F,0x10,0x10,0x1E,0x10,0x10,0x10);
        case 'G': return NA_G5(0x0E,0x11,0x10,0x17,0x11,0x11,0x0F);
        case 'H': return NA_G5(0x11,0x11,0x11,0x1F,0x11,0x11,0x11);
        case 'I': return NA_G5(0x0E,0x04,0x04,0x04,0x04,0x04,0x0E);
        case 'K': return NA_G5(0x11,0x12,0x14,0x18,0x14,0x12,0x11);
        case 'L': return NA_G5(0x10,0x10,0x10,0x10,0x10,0x10,0x1F);
        case 'M': return NA_G5(0x11,0x1B,0x15,0x15,0x11,0x11,0x11);
        case 'N': return NA_G5(0x11,0x19,0x15,0x13,0x11,0x11,0x11);
        case 'O': return NA_G5(0x0E,0x11,0x11,0x11,0x11,0x11,0x0E);
        case 'P': return NA_G5(0x1E,0x11,0x11,0x1E,0x10,0x10,0x10);
        case 'R': return NA_G5(0x1E,0x11,0x11,0x1E,0x14,0x12,0x11);
        case 'S': return NA_G5(0x0F,0x10,0x10,0x0E,0x01,0x01,0x1E);
        case 'T': return NA_G5(0x1F,0x04,0x04,0x04,0x04,0x04,0x04);
        case 'U': return NA_G5(0x11,0x11,0x11,0x11,0x11,0x11,0x0E);
        case 'V': return NA_G5(0x11,0x11,0x11,0x11,0x11,0x0A,0x04);
        case 'W': return NA_G5(0x11,0x11,0x11,0x15,0x15,0x1B,0x11);
        case 'X': return NA_G5(0x11,0x11,0x0A,0x04,0x0A,0x11,0x11);
        case 'Y': return NA_G5(0x11,0x11,0x0A,0x04,0x04,0x04,0x04);
        case '.': return NA_G5(0x00,0x00,0x00,0x00,0x00,0x06,0x06);
        case ':': return NA_G5(0x00,0x06,0x06,0x00,0x06,0x06,0x00);
        case '-': return NA_G5(0x00,0x00,0x00,0x1F,0x00,0x00,0x00);
        case '+': return NA_G5(0x00,0x04,0x04,0x1F,0x04,0x04,0x00);
        case '/': return NA_G5(0x01,0x02,0x02,0x04,0x08,0x08,0x10);
        case '%': return NA_G5(0x19,0x1A,0x02,0x04,0x08,0x0B,0x13);
        case '(': return NA_G5(0x02,0x04,0x08,0x08,0x08,0x04,0x02);
        case ')': return NA_G5(0x08,0x04,0x02,0x02,0x02,0x04,0x08);
        default:  return 0ULL;
    }
}

static na_u32 na_strlen(const char *s, na_u32 cap) {
    na_u32 n = 0u;
    if (!s) return 0u;
    while (s[n] != '\0' && n < cap) n++;
    return n;
}

static int na_text_hit(const char *s, na_u32 len, na_u32 rx, na_u32 ry) {
    if (ry >= 7u || len == 0u) return 0;
    na_u32 gi = rx / 6u;
    na_u32 gc = rx % 6u;
    if (gi >= len || gc >= 5u) return 0;
    na_u64 g = na_glyph_35((na_u8)s[gi]);
    if (g == 0ULL) return 0;
    na_u32 rowbits = (na_u32)((g >> (ry * 5u)) & 0x1Fu);
    return ((rowbits & (0x10u >> gc)) != 0u) ? 1 : 0;
}

na_u16 nd_acutance_under_rgba4444(na_u16 dst_hud, na_u16 src_px) {
    na_u32 sa = (na_u32)(src_px & 0xFu);
    if (sa == 0u) return dst_hud;
    na_u32 da = (na_u32)(dst_hud & 0xFu);
    if (da == 0u) return src_px;
    if (da == 15u) return dst_hud; /* Preserve opaque Sony HUD glyphs 100% untouched */
    na_u32 sr = (na_u32)((src_px >> 12u) & 0xFu);
    na_u32 sg = (na_u32)((src_px >>  8u) & 0xFu);
    na_u32 sb = (na_u32)((src_px >>  4u) & 0xFu);
    na_u32 dr = (na_u32)((dst_hud >> 12u) & 0xFu);
    na_u32 dg = (na_u32)((dst_hud >>  8u) & 0xFu);
    na_u32 db = (na_u32)((dst_hud >>  4u) & 0xFu);
    na_u32 inv_da = 15u - da;
    na_u32 w_dst  = da * 15u;
    na_u32 w_src  = sa * inv_da;
    na_u32 oa_225 = w_dst + w_src;
    if (oa_225 == 0u) return 0u;
    na_u32 half = oa_225 >> 1u;
    na_u32 or4  = (dr * w_dst + sr * w_src + half) / oa_225;
    na_u32 og4  = (dg * w_dst + sg * w_src + half) / oa_225;
    na_u32 ob4  = (db * w_dst + sb * w_src + half) / oa_225;
    na_u32 oa4  = (oa_225 + 7u) / 15u;
    if (or4 > 15u) or4 = 15u;
    if (og4 > 15u) og4 = 15u;
    if (ob4 > 15u) ob4 = 15u;
    if (oa4 > 15u) oa4 = 15u;
    return (na_u16)((or4 << 12u) | (og4 << 8u) | (ob4 << 4u) | oa4);
}

static na_u32 na_under_abgr8888(na_u32 dst_hud, na_u16 src_px) {
    na_u32 sa4 = (na_u32)(src_px & 0xFu);
    if (sa4 == 0u) return dst_hud;
    na_u32 da = (dst_hud >> 24u) & 0xFFu;
    if (da == 255u) return dst_hud;
    na_u32 sr = ((na_u32)((src_px >> 12u) & 0xFu)) * 17u;
    na_u32 sg = ((na_u32)((src_px >>  8u) & 0xFu)) * 17u;
    na_u32 sb = ((na_u32)((src_px >>  4u) & 0xFu)) * 17u;
    na_u32 sa = sa4 * 17u;
    if (da == 0u) return (sa << 24u) | (sb << 16u) | (sg << 8u) | sr;
    na_u32 dr = dst_hud & 0xFFu;
    na_u32 dg = (dst_hud >> 8u)  & 0xFFu;
    na_u32 db = (dst_hud >> 16u) & 0xFFu;
    na_u32 inv_da = 255u - da;
    na_u32 w_dst  = da * 255u;
    na_u32 w_src  = sa * inv_da;
    na_u32 out_a  = w_dst + w_src;
    if (out_a == 0u) return 0u;
    na_u32 half = out_a >> 1u;
    na_u32 or8  = (dr * w_dst + sr * w_src + half) / out_a;
    na_u32 og8  = (dg * w_dst + sg * w_src + half) / out_a;
    na_u32 ob8  = (db * w_dst + sb * w_src + half) / out_a;
    na_u32 oa8  = (out_a + 127u) / 255u;
    if (or8 > 255u) or8 = 255u;
    if (og8 > 255u) og8 = 255u;
    if (ob8 > 255u) ob8 = 255u;
    if (oa8 > 255u) oa8 = 255u;
    return (oa8 << 24u) | (ob8 << 16u) | (og8 << 8u) | or8;
}

static na_u32 na_put_px(void *dst, na_u32 bw, na_u32 bh, na_u32 rowpx, na_u32 fmt,
                        na_i32 x, na_i32 y, na_u16 px16) {
    if (x < 0 || y < 0 || (na_u32)x >= bw || (na_u32)y >= bh) return 0u;
    /* Hard safe-band clamp: 0 px on Sony top bar (y < 48) and bottom bar (y >= 432)! */
    na_u32 top_lim = (bh >= 460u) ? ND_ACUTANCE_SAFE_Y_MIN : 24u;
    na_u32 bot_lim = (bh >= 460u) ? (bh - 48u) : (bh - 24u);
    if ((na_u32)y < top_lim || (na_u32)y >= bot_lim) return 0u;
    if (fmt == 1u) {
        na_u16 *p = (na_u16 *)dst + (na_u32)y * rowpx + (na_u32)x;
        *p = nd_acutance_under_rgba4444(*p, px16);
        return 1u;
    } else if (fmt == 2u) {
        na_u32 *p = (na_u32 *)dst + (na_u32)y * rowpx + (na_u32)x;
        *p = na_under_abgr8888(*p, px16);
        return 1u;
    }
    return 0u;
}

na_u32 nd_acutance_render_hud_offbmp(
    void *dst,
    na_u32 bw,
    na_u32 bh,
    na_u32 rowpx,
    na_u32 fmt,
    const nd_advisor_result_t *nd_opt,
    const acutance_sample_t *acu_opt,
    na_u32 src_w,
    na_u32 src_h)
{
    if (!dst || bw < 320u || bh < 240u || rowpx < bw || (fmt != 1u && fmt != 2u)) {
        return 0u;
    }

    na_u32 written = 0u;

    /* ---------------------------------------------------------------------
     * A. Smart ND Filter Advisor — Single-Line Glass Pill (y = 54..75 on 640x480)
     * --------------------------------------------------------------------- */
    if (nd_opt && nd_opt->valid && nd_opt->hud_str[0] != '\0') {
        na_u32 ng = na_strlen(nd_opt->hud_str, ND_HUD_STR_CAP);
        na_u32 text_w = (ng > 0u) ? (ng * 6u - 1u) : 0u;
        na_u32 pad_x  = 11u;
        na_u32 pill_w = text_w + 2u * pad_x;
        if (pill_w > bw - 24u) pill_w = bw - 24u;
        na_u32 pill_h = 22u;
        na_u32 px0 = (bw - pill_w) / 2u;
        na_u32 py0 = (bh >= 460u) ? 54u : 28u; /* strictly >= 48 (0 px on Sony top bar!) */
        na_u32 gx0 = pad_x;
        na_u32 gy0 = (pill_h - 7u) / 2u;

        na_u16 accent16 = (nd_opt->nd_stops == 0u) ? 0x1ECFu
                        : ((nd_opt->nd_stops >= 7u) ? 0xF53Fu : 0xFA2Fu);
        na_u16 glass16  = 0x111Du;
        na_u16 border16 = 0x567Du;
        na_u16 text16   = 0xFFFFu;

        for (na_u32 dy = 0u; dy < pill_h; dy++) {
            for (na_u32 dx = 0u; dx < pill_w; dx++) {
                if ((dy == 0u || dy == pill_h - 1u) && (dx == 0u || dx == pill_w - 1u)) continue;
                na_u16 col = glass16;
                if (dx <= 3u && dy > 0u && dy < pill_h - 1u) {
                    col = accent16;
                } else if (dy == 0u || dy == pill_h - 1u || dx == 0u || dx == pill_w - 1u) {
                    col = border16;
                } else if (dy >= gy0 && dy < gy0 + 7u && dx >= gx0 &&
                           na_text_hit(nd_opt->hud_str, ng, dx - gx0, dy - gy0)) {
                    col = text16;
                }
                written += na_put_px(dst, bw, bh, rowpx, fmt,
                                     (na_i32)(px0 + dx), (na_i32)(py0 + dy), col);
            }
        }
    }

    /* ---------------------------------------------------------------------
     * B. Local Acutance Focus Box Brackets + Micro-Sharpness Peak Gauge Bar
     *    Gauge docked cleanly at y = 376..421 (0 px on Sony bottom bar y >= 432!)
     * --------------------------------------------------------------------- */
    if (acu_opt) {
        na_u16 fill16   = 0x3CEFu; /* Cool Cinema Cyan (<75%) */
        na_u16 accent16 = 0x3CEFu;
        if (acu_opt->valid) {
            if (acu_opt->at_peak) {
                fill16   = 0x1ECFu; /* Emerald Green critical f/1.2 lock! */
                accent16 = 0x1ECFu;
            } else if (acu_opt->cur_pct >= 75u) {
                fill16   = 0xFA2Fu; /* Warm Amber approaching peak */
                accent16 = 0xFA2Fu;
            }
        } else {
            fill16   = 0x678Du;
            accent16 = 0x789Du;
        }

        /* Optional crisp focus box corner brackets projected into screen coords */
        if (src_w >= 16u && src_h >= 16u && acu_opt->roi_w >= 8u && acu_opt->roi_h >= 8u) {
            na_u32 bx0 = (acu_opt->roi_x * bw) / src_w;
            na_u32 by0 = (acu_opt->roi_y * bh) / src_h;
            na_u32 bx1 = ((acu_opt->roi_x + acu_opt->roi_w) * bw) / src_w;
            na_u32 by1 = ((acu_opt->roi_y + acu_opt->roi_h) * bh) / src_h;
            if (bx1 > bx0 + 12u && by1 > by0 + 12u) {
                na_u32 arm = 12u;
                for (na_u32 k = 0u; k < arm; k++) {
                    /* 2 px crisp corner brackets (top-left, top-right, bot-left, bot-right) */
                    written += na_put_px(dst, bw, bh, rowpx, fmt, (na_i32)(bx0 + k), (na_i32)by0, accent16);
                    written += na_put_px(dst, bw, bh, rowpx, fmt, (na_i32)(bx0 + k), (na_i32)(by0 + 1u), accent16);
                    written += na_put_px(dst, bw, bh, rowpx, fmt, (na_i32)bx0, (na_i32)(by0 + k), accent16);
                    written += na_put_px(dst, bw, bh, rowpx, fmt, (na_i32)(bx0 + 1u), (na_i32)(by0 + k), accent16);

                    written += na_put_px(dst, bw, bh, rowpx, fmt, (na_i32)(bx1 - 1u - k), (na_i32)by0, accent16);
                    written += na_put_px(dst, bw, bh, rowpx, fmt, (na_i32)(bx1 - 1u - k), (na_i32)(by0 + 1u), accent16);
                    written += na_put_px(dst, bw, bh, rowpx, fmt, (na_i32)(bx1 - 1u), (na_i32)(by0 + k), accent16);
                    written += na_put_px(dst, bw, bh, rowpx, fmt, (na_i32)(bx1 - 2u), (na_i32)(by0 + k), accent16);

                    written += na_put_px(dst, bw, bh, rowpx, fmt, (na_i32)(bx0 + k), (na_i32)(by1 - 1u), accent16);
                    written += na_put_px(dst, bw, bh, rowpx, fmt, (na_i32)(bx0 + k), (na_i32)(by1 - 2u), accent16);
                    written += na_put_px(dst, bw, bh, rowpx, fmt, (na_i32)bx0, (na_i32)(by1 - 1u - k), accent16);
                    written += na_put_px(dst, bw, bh, rowpx, fmt, (na_i32)(bx0 + 1u), (na_i32)(by1 - 1u - k), accent16);

                    written += na_put_px(dst, bw, bh, rowpx, fmt, (na_i32)(bx1 - 1u - k), (na_i32)(by1 - 1u), accent16);
                    written += na_put_px(dst, bw, bh, rowpx, fmt, (na_i32)(bx1 - 1u - k), (na_i32)(by1 - 2u), accent16);
                    written += na_put_px(dst, bw, bh, rowpx, fmt, (na_i32)(bx1 - 1u), (na_i32)(by1 - 1u - k), accent16);
                    written += na_put_px(dst, bw, bh, rowpx, fmt, (na_i32)(bx1 - 2u), (na_i32)(by1 - 1u - k), accent16);
                }
            }
        }

        /* Single-pass Acutance Peak Gauge Panel (y = 376..421 on 640x480) */
        const char *hdr = (acu_opt->hud_str[0] != '\0') ? acu_opt->hud_str : "FOCUS PEAK 0%";
        na_u32 hdr_len  = na_strlen(hdr, ACUTANCE_HUD_STR_CAP);
        const char *tag = acu_opt->at_peak ? "LOCK" : "MF";
        na_u32 tag_len  = na_strlen(tag, 8u);

        na_u32 panel_w = 300u;
        if (panel_w > bw - 24u) panel_w = bw - 24u;
        na_u32 panel_h = 46u;
        na_u32 px0 = (bw - panel_w) / 2u;
        na_u32 py0 = (bh >= 460u) ? (bh - 104u) : (bh - 72u); /* y = 376..421 on 640x480 */

        na_u32 bar_x0 = 12u;
        na_u32 bar_y0 = 22u;
        na_u32 bar_w  = panel_w - 24u;
        na_u32 bar_h  = 14u;
        na_u32 cur_w  = (acu_opt->cur_pct * bar_w + 50u) / 100u;
        if (cur_w > bar_w) cur_w = bar_w;
        na_u32 pk_x   = (acu_opt->peak_hold_pct * (bar_w - 1u) + 50u) / 100u;
        if (pk_x >= bar_w) pk_x = bar_w - 1u;

        na_u16 glass16  = 0x111Du;
        na_u16 border16 = 0x567Du;
        na_u16 trough16 = 0x001Cu;
        na_u16 tick16   = 0x678Du;
        na_u16 text16   = 0xFFFFu;
        na_u16 needle16 = 0xFEDFu; /* Full-alpha bright Gold Peak-Hold needle */
        na_u32 tag_x0 = panel_w - 10u - (tag_len * 6u);

        for (na_u32 dy = 0u; dy < panel_h; dy++) {
            for (na_u32 dx = 0u; dx < panel_w; dx++) {
                if ((dy == 0u || dy == panel_h - 1u) && (dx == 0u || dx == panel_w - 1u)) continue;

                na_u16 col = glass16;
                if (dx <= 3u && dy > 0u && dy < panel_h - 1u) {
                    col = accent16;
                } else if (dy == 0u || dy == panel_h - 1u || dx == 0u || dx == panel_w - 1u) {
                    col = border16;
                } else if (dy >= 8u && dy < 15u && dx >= 12u &&
                           na_text_hit(hdr, hdr_len, dx - 12u, dy - 8u)) {
                    col = text16;
                } else if (dy >= 8u && dy < 15u && dx >= tag_x0 &&
                           na_text_hit(tag, tag_len, dx - tag_x0, dy - 8u)) {
                    col = accent16;
                } else if (dy >= bar_y0 && dy < bar_y0 + bar_h &&
                           dx >= bar_x0 && dx < bar_x0 + bar_w) {
                    na_u32 bx = dx - bar_x0;
                    na_u32 by = dy - bar_y0;
                    if (by == 0u || by == bar_h - 1u || bx == 0u || bx == bar_w - 1u) {
                        col = border16;
                    } else if (acu_opt->peak_hold_pct > 0u &&
                               ((bx >= pk_x && bx <= pk_x + 1u) || (pk_x > 0u && bx == pk_x - 1u))) {
                        /* Crisp 3 px Peak-Hold vertical needle (gold core + white center) */
                        col = (bx == pk_x) ? 0xFFFFu : needle16;
                    } else if (bx < cur_w) {
                        /* Subtle segmented micro-bars every 8 px for precision visual read */
                        col = ((bx & 7u) == 7u) ? 0x122Du : fill16;
                    } else {
                        /* Subtle 25/50/75/95% reference ticks inside trough */
                        int is_tick = (bx == bar_w / 4u || bx == bar_w / 2u ||
                                       bx == (bar_w * 3u) / 4u || bx == (bar_w * 95u) / 100u);
                        col = (is_tick && (by <= 3u || by >= bar_h - 4u)) ? tick16 : trough16;
                    }
                }

                written += na_put_px(dst, bw, bh, rowpx, fmt,
                                     (na_i32)(px0 + dx), (na_i32)(py0 + dy), col);
            }
        }
    }

    return written;
}
