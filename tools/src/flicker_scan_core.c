/*
 * flicker_scan_core.c — Wave 32 1-Tap Auto Anti-Flicker & LED-Wall Banding Scanner
 * Target: Sony ILCE-7CM2 (a7C II, Firmware Ver. 2.01) — ARMv8.0-A Cortex-A53
 *
 * Pure freestanding integer / fixed-point C11:
 *   - 0 floating-point, 0 SIMD/NEON, 0 libc, 0 libm, 0 malloc, 0 ADRP, 0 LSE, 0 NVRAM
 *   - 2..4 consecutive packed UYVY8 PRC frames -> per-row luma minus temporal baseline
 *   - Exact DC-orthogonalized integer DFT spatial-frequency sweep over Ver. 2.01 IMX710
 *     rolling-shutter readout time (45.0..1000.0 Hz, 0.1 Hz fine zoom resolution)
 *   - Nearest flicker-free shutter speed (k / f_band) + Porter-Duff UNDER RGBA4444 HUD
 */
#include "flicker_scan_core.h"

/* =========================================================================
 * 1. Exact Q14 Quarter-Wave Cosine Table (65 pts, [0..pi/2], linear interp)
 * ========================================================================= */
static const fs_i16 k_fs_cos_q14[65] = {
    16384, 16379, 16364, 16340, 16305, 16261, 16207, 16143,
    16069, 15986, 15893, 15791, 15679, 15557, 15426, 15286,
    15137, 14978, 14811, 14635, 14449, 14256, 14053, 13842,
    13623, 13395, 13160, 12916, 12665, 12406, 12140, 11866,
    11585, 11297, 11003, 10702, 10394, 10080,  9760,  9434,
     9102,  8765,  8423,  8076,  7723,  7366,  7005,  6639,
     6270,  5897,  5520,  5139,  4756,  4370,  3981,  3590,
     3196,  2801,  2404,  2006,  1606,  1205,   804,   402,
        0
};

/* Evaluate cos(phase) in Q14 [-16384..+16384] where phase wraps at 2^32 == 2*pi. */
static fs_i32 fs_cos_q14(fs_u32 phase) {
    fs_u32 quad = phase >> 30u;
    fs_u32 sub  = (phase & 0x3FFFFFFFu); /* [0 .. 2^30 - 1] -> [0 .. pi/2) */
    if (quad == 1u || quad == 3u) {
        sub = 0x40000000u - sub;
    }
    /* Index in [0..64], fractional 16-bit interpolant from lower bits */
    fs_u32 idx  = sub >> 24u; /* 0..64 */
    fs_i32 val;
    if (idx >= 64u) {
        val = (fs_i32)k_fs_cos_q14[64];
    } else {
        fs_u32 frac = (sub >> 12u) & 0xFFFu; /* 12-bit frac in [0..4095] */
        fs_i32 c0   = (fs_i32)k_fs_cos_q14[idx];
        fs_i32 c1   = (fs_i32)k_fs_cos_q14[idx + 1u];
        fs_i32 diff = (c1 - c0) * (fs_i32)frac;
        val = c0 + ((diff >= 0) ? ((diff + 2048) >> 12) : -(((-diff) + 2048) >> 12));
    }
    return (quad == 1u || quad == 2u) ? -val : val;
}

static fs_i32 fs_sin_q14(fs_u32 phase) {
    /* sin(x) = cos(x - pi/2) */
    return fs_cos_q14(phase - 0x40000000u);
}

/* Pure 64-bit integer square root (floor(sqrt(x))). */
static fs_u64 fs_isqrt64(fs_u64 x) {
    if (x == 0ULL) return 0ULL;
    fs_u64 res = 0ULL;
    fs_u64 bit = 1ULL << 62u;
    while (bit > x) bit >>= 2u;
    while (bit != 0ULL) {
        if (x >= res + bit) {
            x -= res + bit;
            res = (res >> 1u) + bit;
        } else {
            res >>= 1u;
        }
        bit >>= 2u;
    }
    return res;
}

/* Compute exact 32-bit phase increment per row:
 *   dphi = round((f_hz_x10 * t_ro_us / (1e7 * rows)) * 2^32)
 * Uses split 16-bit shifts to guarantee zero 64-bit overflow for any valid input. */
static fs_u32 fs_phase_step(fs_u32 f_hz_x10, fs_u32 t_ro_us, fs_u32 rows) {
    fs_u64 den = 10000000ULL * (fs_u64)rows;
    fs_u64 num = (fs_u64)f_hz_x10 * (fs_u64)t_ro_us;
    fs_u64 rem = num % den;
    fs_u64 hi  = (rem << 16u) / den;
    fs_u64 r1  = (rem << 16u) % den;
    fs_u64 lo  = ((r1 << 16u) + (den >> 1u)) / den;
    return (fs_u32)((hi << 16u) + lo);
}

/* =========================================================================
 * 2. Readout Presets & Flicker-Free Shutter Speed Calculator
 * ========================================================================= */
fs_u32 flicker_readout_us_for_mode(flicker_readout_mode_t mode) {
    switch (mode) {
        case FLICKER_MODE_4K24P:     return FLICKER_TRO_4K24P_US;
        case FLICKER_MODE_FF_4K60P:  return FLICKER_TRO_FF4K60P_US;
        case FLICKER_MODE_1080P120P: return FLICKER_TRO_1080P120P_US;
        case FLICKER_MODE_6K30P:     return FLICKER_TRO_6K30P_US;
        default:                     return FLICKER_TRO_4K24P_US;
    }
}

/* Nearest flicker-free shutter denominator D_k = f_band / k (exposure T = k / f_band)
 * minimizing EV stop distance |log2(D_k / D_cur)| == max(D_k, D_cur) / min(D_k, D_cur). */
fs_u32 flicker_calc_best_shutter_den_x10(
    fs_u32 f_band_hz_x10,
    fs_u32 cur_shutter_den_x10,
    fs_u32 min_shutter_den_x10,
    fs_u32 *out_cycles_k)
{
    if (out_cycles_k) *out_cycles_k = 1u;
    if (f_band_hz_x10 == 0u) return cur_shutter_den_x10;
    if (cur_shutter_den_x10 == 0u) cur_shutter_den_x10 = 500u; /* Default 1/50.0 s */
    if (min_shutter_den_x10 == 0u) min_shutter_den_x10 = 240u; /* Default 1/24.0 s floor */

    fs_u32 best_den = f_band_hz_x10;
    fs_u32 best_k   = 1u;
    fs_u64 best_num = 1000000ULL;
    fs_u64 best_den_r = 1ULL;
    int have_any = 0;

    for (fs_u32 k = 1u; k <= 32u; k++) {
        fs_u32 cand = (f_band_hz_x10 + (k >> 1u)) / k;
        if (cand < min_shutter_den_x10 && have_any) {
            break;
        }
        if (cand == 0u) break;

        fs_u64 hi = (cand >= cur_shutter_den_x10) ? (fs_u64)cand : (fs_u64)cur_shutter_den_x10;
        fs_u64 lo = (cand >= cur_shutter_den_x10) ? (fs_u64)cur_shutter_den_x10 : (fs_u64)cand;
        /* Compare ratio hi/lo < best_num/best_den_r via exact cross-multiply (0 FP!) */
        if (!have_any || (hi * best_den_r < best_num * lo)) {
            best_den   = cand;
            best_k     = k;
            best_num   = hi;
            best_den_r = lo;
            have_any   = 1;
        }
        if (cand < min_shutter_den_x10) {
            break;
        }
    }
    if (out_cycles_k) *out_cycles_k = best_k;
    return best_den;
}

/* =========================================================================
 * 3. Exact DC-Orthogonalized Integer DFT Spatial-Frequency Evaluator
 *    Projects zero-mean temporal residual frames onto exact DC-orthogonalized
 *    span{cos, sin} via Q10 2x2 Gram matrix (0.0 Hz bias down to <0.4 cycles,
 *    strictly overflow-proof in signed 64-bit integer arithmetic!).
 * ========================================================================= */
static fs_u64 fs_eval_freq_energy(
    const fs_i32 x0[FLICKER_MAX_FRAMES][FLICKER_MAX_ROWS],
    fs_u32 num_frames,
    fs_u32 rows,
    fs_u32 f_hz_x10,
    fs_u32 t_ro_us)
{
    fs_u32 dphi  = fs_phase_step(f_hz_x10, t_ro_us, rows);
    fs_u32 phase = 0u;

    fs_i64 sum_c  = 0;
    fs_i64 sum_s  = 0;
    fs_i64 sum_cc = 0;
    fs_i64 sum_ss = 0;
    fs_i64 sum_cs = 0;
    fs_i64 rc[FLICKER_MAX_FRAMES];
    fs_i64 rs[FLICKER_MAX_FRAMES];
    for (fs_u32 k = 0u; k < num_frames; k++) {
        rc[k] = 0;
        rs[k] = 0;
    }

    for (fs_u32 r = 0u; r < rows; r++) {
        fs_i32 c = fs_cos_q14(phase);
        fs_i32 s = fs_sin_q14(phase);
        phase += dphi;

        sum_c  += (fs_i64)c;
        sum_s  += (fs_i64)s;
        sum_cc += (fs_i64)c * (fs_i64)c;
        sum_ss += (fs_i64)s * (fs_i64)s;
        sum_cs += (fs_i64)c * (fs_i64)s;

        for (fs_u32 k = 0u; k < num_frames; k++) {
            fs_i64 xv = (fs_i64)x0[k][r];
            rc[k] += xv * (fs_i64)c;
            rs[k] += xv * (fs_i64)s;
        }
    }

    /* Centered 2x2 Gram matrix in Q10 (c^2 is Q28 -> >> 18 == Q10; max ~5.2e5) */
    fs_i64 rows_i = (fs_i64)rows;
    fs_i64 gcc = (sum_cc - (sum_c * sum_c) / rows_i) >> 18;
    fs_i64 gss = (sum_ss - (sum_s * sum_s) / rows_i) >> 18;
    fs_i64 gcs = (sum_cs - (sum_c * sum_s) / rows_i) >> 18;
    fs_i64 det_q20 = gcc * gss - gcs * gcs;
    fs_i64 det_q10 = det_q20 >> 10;
    if (det_q10 <= 32) return 0ULL;

    fs_u64 e_fit_tot = 0ULL;
    for (fs_u32 k = 0u; k < num_frames; k++) {
        /* Dynamic precision shift so even weak signals retain >=18 bits with 0 overflow */
        fs_i64 ac = (rc[k] >= 0) ? rc[k] : -rc[k];
        fs_i64 as = (rs[k] >= 0) ? rs[k] : -rs[k];
        fs_i64 mx = (ac > as) ? ac : as;
        fs_u32 sh = (mx < (1LL << 26)) ? 10u : ((mx < (1LL << 29)) ? 12u : 14u);
        fs_i64 rcs = (rc[k] >= 0) ? ((rc[k] + (1LL << (sh - 1u))) >> sh)
                                  : -(((-rc[k]) + (1LL << (sh - 1u))) >> sh);
        fs_i64 rss = (rs[k] >= 0) ? ((rs[k] + (1LL << (sh - 1u))) >> sh)
                                  : -(((-rs[k]) + (1LL << (sh - 1u))) >> sh);
        fs_i64 num = gss * (rcs * rcs) - 2LL * gcs * (rcs * rss) + gcc * (rss * rss);
        if (num > 0) {
            /* Recover exact Q8 energy regardless of dynamic shift `sh` (sh=14 -> *1, sh=12 -> /16, sh=10 -> /256) */
            fs_u32 down = (14u - sh) * 2u;
            e_fit_tot += (fs_u64)(num / det_q10) >> down;
        }
    }
    return e_fit_tot;
}

/* =========================================================================
 * 4. Freestanding String Formatting & HUD String Builder
 * ========================================================================= */
static fs_u32 fs_append_ch(char *dst, fs_u32 pos, fs_u32 cap, char c) {
    if (pos + 1u < cap) {
        dst[pos++] = c;
        dst[pos]   = '\0';
    }
    return pos;
}

static fs_u32 fs_append_str(char *dst, fs_u32 pos, fs_u32 cap, const char *s) {
    if (!s) return pos;
    while (*s && pos + 1u < cap) {
        dst[pos++] = *s++;
    }
    if (cap > 0u) dst[pos] = '\0';
    return pos;
}

static fs_u32 fs_append_u32(char *dst, fs_u32 pos, fs_u32 cap, fs_u32 v) {
    char tmp[12];
    fs_u32 n = 0u;
    if (v == 0u) return fs_append_ch(dst, pos, cap, '0');
    while (v > 0u && n < 10u) {
        tmp[n++] = (char)('0' + (v % 10u));
        v /= 10u;
    }
    while (n > 0u) pos = fs_append_ch(dst, pos, cap, tmp[--n]);
    return pos;
}

static fs_u32 fs_append_x10(char *dst, fs_u32 pos, fs_u32 cap, fs_u32 v_x10) {
    pos = fs_append_u32(dst, pos, cap, v_x10 / 10u);
    pos = fs_append_ch(dst, pos, cap, '.');
    pos = fs_append_ch(dst, pos, cap, (char)('0' + (v_x10 % 10u)));
    return pos;
}

fs_u32 flicker_format_hud_string(
    const flicker_scan_result_t *res,
    char *dst,
    fs_u32 cap)
{
    if (!dst || cap == 0u) return 0u;
    dst[0] = '\0';
    if (!res || !res->valid || !res->detected) {
        return fs_append_str(dst, 0u, cap, "CLEAN \xc2\xb7 NO FLICKER");
    }
    fs_u32 pos = 0u;
    if (res->src_kind == (fs_u32)FLICKER_SRC_MAINS) {
        pos = fs_append_str(dst, pos, cap, "BAND ");
    } else {
        pos = fs_append_str(dst, pos, cap, "LED ");
    }
    pos = fs_append_x10(dst, pos, cap, res->f_band_hz_x10);
    pos = fs_append_str(dst, pos, cap, "HZ -> SET 1/");
    pos = fs_append_x10(dst, pos, cap, res->rec_shutter_den_x10);
    return pos;
}

/* =========================================================================
 * 5. Main 1-Tap Anti-Flicker / LED-Wall Banding Scanner Entry Point
 * ========================================================================= */
int flicker_scan_uyvy_frames(
    const fs_u8 *const *frames,
    fs_u32 num_frames,
    fs_u32 src_w,
    fs_u32 src_h,
    fs_u32 row_stride_bytes,
    const flicker_scan_cfg_t *cfg,
    flicker_scan_result_t *out)
{
    if (!out) return 0;
    /* Zero output struct explicitly without libc memset */
    {
        volatile fs_u8 *zp = (volatile fs_u8 *)out;
        for (fs_u32 i = 0u; i < (fs_u32)sizeof(*out); i++) zp[i] = 0u;
    }

    if (!frames || !cfg ||
        num_frames < FLICKER_MIN_FRAMES || num_frames > FLICKER_MAX_FRAMES ||
        src_w < 16u || src_h < 32u || src_h > FLICKER_MAX_ROWS ||
        row_stride_bytes < src_w * 2u ||
        cfg->t_ro_us < 1000u || cfg->t_ro_us > 100000u) {
        (void)flicker_format_hud_string(out, out->hud_str, FLICKER_HUD_STR_CAP);
        return 0;
    }
    for (fs_u32 k = 0u; k < num_frames; k++) {
        if (!frames[k]) {
            (void)flicker_format_hud_string(out, out->hud_str, FLICKER_HUD_STR_CAP);
            return 0;
        }
    }

    /* 1. Per-row mean luma in Q8 for each frame (odd bytes of packed UYVY8) */
    fs_i32 row_q8[FLICKER_MAX_FRAMES][FLICKER_MAX_ROWS];
    fs_i32 base_q8[FLICKER_MAX_ROWS];
    fs_u32 x_step = (src_w > 320u) ? 2u : 1u;

    for (fs_u32 r = 0u; r < src_h; r++) {
        fs_i64 sum_frames = 0;
        for (fs_u32 k = 0u; k < num_frames; k++) {
            const fs_u8 *row = frames[k] + (fs_u64)r * (fs_u64)row_stride_bytes;
            fs_u32 y_sum = 0u;
            fs_u32 cnt   = 0u;
            for (fs_u32 x = 0u; x < src_w; x += x_step) {
                y_sum += (fs_u32)row[(x << 1u) + 1u];
                cnt++;
            }
            fs_i32 mean_q8 = (cnt > 0u) ? (fs_i32)(((fs_u64)y_sum << 8u) / (fs_u64)cnt) : 0;
            row_q8[k][r] = mean_q8;
            sum_frames += (fs_i64)mean_q8;
        }
        base_q8[r] = (fs_i32)(sum_frames / (fs_i64)num_frames);
    }

    /* 2. Subtract temporal baseline (completely removes static scene structure!)
     *    and compute full-Q8 baseline-normalized Q4 residual (cancels multiplicative scene contrast)
     *    plus raw Q4 residual (for physical peak-to-peak luma amplitude). */
    fs_i32 x_norm[FLICKER_MAX_FRAMES][FLICKER_MAX_ROWS];
    fs_i32 x_raw[FLICKER_MAX_FRAMES][FLICKER_MAX_ROWS];
    fs_u64 e_tot_norm = 0ULL;
    fs_u64 e_tot_raw  = 0ULL;

    for (fs_u32 k = 0u; k < num_frames; k++) {
        fs_i64 sum_n = 0;
        fs_i64 sum_r = 0;
        for (fs_u32 r = 0u; r < src_h; r++) {
            fs_i32 diff_q8 = row_q8[k][r] - base_q8[r];
            fs_i32 raw_q4  = (diff_q8 >= 0) ? ((diff_q8 + 8) >> 4) : -(((-diff_q8) + 8) >> 4);
            fs_i32 denom_q8 = base_q8[r];
            if (denom_q8 < 8192) denom_q8 = 8192; /* 32.0 luma code floor */
            /* Normalized to 128-luma equivalent in Q4 using full Q8 baseline precision! */
            fs_i32 norm_q4 = (fs_i32)(((fs_i64)diff_q8 * 2048LL) / (fs_i64)denom_q8);
            if (norm_q4 >  4095) norm_q4 =  4095;
            if (norm_q4 < -4095) norm_q4 = -4095;
            x_raw[k][r]  = raw_q4;
            x_norm[k][r] = norm_q4;
            sum_r += (fs_i64)raw_q4;
            sum_n += (fs_i64)norm_q4;
        }
        /* Remove per-frame spatial DC offset (cancels uniform global exposure drift!) */
        fs_i32 mean_r = (fs_i32)(sum_r / (fs_i64)src_h);
        fs_i32 mean_n = (fs_i32)(sum_n / (fs_i64)src_h);
        for (fs_u32 r = 0u; r < src_h; r++) {
            fs_i32 vr = x_raw[k][r]  - mean_r;
            fs_i32 vn = x_norm[k][r] - mean_n;
            x_raw[k][r]  = vr;
            x_norm[k][r] = vn;
            e_tot_raw  += (fs_u64)((fs_i64)vr * (fs_i64)vr);
            e_tot_norm += (fs_u64)((fs_i64)vn * (fs_i64)vn);
        }
    }

    out->valid           = 1u;
    out->rows_analyzed   = src_h;
    out->frames_analyzed = num_frames;
    out->t_ro_us         = cfg->t_ro_us;
    out->readout_mode    = cfg->readout_mode;

    /* Fast clean-scene exit if temporal residual energy is near zero */
    if (e_tot_raw < (fs_u64)num_frames * (fs_u64)src_h * 4ULL || e_tot_norm == 0ULL) {
        out->detected = 0u;
        out->src_kind = (fs_u32)FLICKER_SRC_CLEAN;
        (void)flicker_format_hud_string(out, out->hud_str, FLICKER_HUD_STR_CAP);
        return 1;
    }

    /* 3. Stage 1: Coarse spatial-frequency sweep 45.0..1000.0 Hz in 5.0 Hz steps (192 pts) */
    fs_u64 coarse_pow[192];
    fs_u64 sorted_pow[192];
    fs_u64 best_pow = 0ULL;
    fs_u32 best_idx = 0u;
    fs_u32 best_f   = FLICKER_MIN_HZ_X10;

    for (fs_u32 i = 0u; i < 192u; i++) {
        fs_u32 f_x10 = FLICKER_MIN_HZ_X10 + i * 50u;
        fs_u64 p = fs_eval_freq_energy(x_norm, num_frames, src_h, f_x10, cfg->t_ro_us);
        coarse_pow[i] = p;
        sorted_pow[i] = p;
        if (p > best_pow) {
            best_pow = p;
            best_idx = i;
            best_f   = f_x10;
        }
    }

    /* Populate 64-bin HUD spectrum sparkline (max-pool 3 coarse bins per HUD column) */
    if (best_pow > 0ULL) {
        for (fs_u32 b = 0u; b < FLICKER_SPECTRUM_BINS; b++) {
            fs_u64 mx = coarse_pow[b * 3u];
            if (coarse_pow[b * 3u + 1u] > mx) mx = coarse_pow[b * 3u + 1u];
            if (coarse_pow[b * 3u + 2u] > mx) mx = coarse_pow[b * 3u + 2u];
            fs_u64 scaled = (mx * 255ULL + (best_pow >> 1u)) / best_pow;
            if (scaled > 255ULL) scaled = 255ULL;
            out->spectrum[b] = (fs_u8)scaled;
        }
    }
    out->peak_bin = (fs_u8)(best_idx / 3u);

    /* Insertion sort 192 entries for exact median noise floor (0 malloc, ~2 us) */
    for (fs_u32 i = 1u; i < 192u; i++) {
        fs_u64 key = sorted_pow[i];
        fs_u32 j = i;
        while (j > 0u && sorted_pow[j - 1u] > key) {
            sorted_pow[j] = sorted_pow[j - 1u];
            j--;
        }
        sorted_pow[j] = key;
    }
    fs_u64 median_pow = sorted_pow[96];
    if (median_pow == 0ULL) median_pow = 1ULL;

    /* 4. Stage 2: Fine zoom sweep (+/- 6.0 Hz in 0.5 Hz steps, then +/- 0.8 Hz in 0.1 Hz steps) */
    fs_u32 lo1 = (best_f > FLICKER_MIN_HZ_X10 + 60u) ? (best_f - 60u) : FLICKER_MIN_HZ_X10;
    fs_u32 hi1 = (best_f + 60u <= FLICKER_MAX_HZ_X10) ? (best_f + 60u) : FLICKER_MAX_HZ_X10;
    fs_u32 fine_f   = best_f;
    fs_u64 fine_pow = best_pow;
    for (fs_u32 f = lo1; f <= hi1; f += 5u) {
        fs_u64 p = fs_eval_freq_energy(x_norm, num_frames, src_h, f, cfg->t_ro_us);
        if (p > fine_pow) {
            fine_pow = p;
            fine_f   = f;
        }
    }

    fs_u32 lo2 = (fine_f > FLICKER_MIN_HZ_X10 + 8u) ? (fine_f - 8u) : FLICKER_MIN_HZ_X10;
    fs_u32 hi2 = (fine_f + 8u <= FLICKER_MAX_HZ_X10) ? (fine_f + 8u) : FLICKER_MAX_HZ_X10;
    fs_u32 exact_f   = fine_f;
    fs_u64 exact_pow = fine_pow;
    for (fs_u32 f = lo2; f <= hi2; f += 1u) {
        fs_u64 p = fs_eval_freq_energy(x_norm, num_frames, src_h, f, cfg->t_ro_us);
        if (p > exact_pow) {
            exact_pow = p;
            exact_f   = f;
        }
    }

    /* Evaluate raw luma amplitude at the winning exact frequency */
    fs_u64 raw_peak_pow = fs_eval_freq_energy(x_raw, num_frames, src_h, exact_f, cfg->t_ro_us);
    fs_u64 denom_nh = (fs_u64)num_frames * (fs_u64)src_h;
    fs_u64 rms_q8   = fs_isqrt64((raw_peak_pow * 256ULL) / denom_nh);
    fs_u32 amp_q8   = (fs_u32)((rms_q8 * 2896ULL + 512ULL) >> 10u); /* 2*sqrt(2) * rms in Q8 */

    fs_u32 r2_pm = (fs_u32)((exact_pow * 1000ULL + (e_tot_norm >> 1u)) / e_tot_norm);
    if (r2_pm > 1000u) r2_pm = 1000u;

    fs_u64 snr_calc = (exact_pow * 10ULL + (median_pow >> 1u)) / median_pow;
    if (snr_calc > 9999ULL) snr_calc = 9999ULL;
    fs_u32 snr_x10 = (fs_u32)snr_calc;

    out->amp_q8      = amp_q8;
    out->r2_permille = r2_pm;
    out->snr_x10     = snr_x10;

    /* 5. Strict 3-gate detection decision (eliminates false positives on noise & clean scenes!):
     *    - Gate A: Peak-to-peak temporal banding >= 1.25 luma codes (amp_q8 >= 320)
     *    - Gate B: Single-frequency sinusoidal coherence R^2 >= 0.30 (r2_permille >= 300)
     *    - Gate C: Spectral peak >= 5.0x median floor (snr_x10 >= 50) */
    if (amp_q8 >= 320u && r2_pm >= 300u && snr_x10 >= 50u) {
        /* Classify Mains (50/60/100/120 Hz within +/- 1.5 Hz) vs LED PWM */
        static const fs_u32 k_mains[4] = { 500u, 600u, 1000u, 1200u };
        fs_u32 is_mains = 0u;
        for (fs_u32 m = 0u; m < 4u; m++) {
            fs_u32 diff = (exact_f >= k_mains[m]) ? (exact_f - k_mains[m]) : (k_mains[m] - exact_f);
            if (diff <= 15u) {
                is_mains = 1u;
                break;
            }
        }
        out->detected      = 1u;
        out->src_kind      = is_mains ? (fs_u32)FLICKER_SRC_MAINS : (fs_u32)FLICKER_SRC_LED_PWM;
        out->f_band_hz_x10 = exact_f;
        out->rec_shutter_den_x10 = flicker_calc_best_shutter_den_x10(
            exact_f, cfg->cur_shutter_den_x10, cfg->min_shutter_den_x10, &out->rec_cycles_k);
        if (exact_f >= FLICKER_MIN_HZ_X10) {
            fs_u32 bidx = ((exact_f - FLICKER_MIN_HZ_X10) / 50u) / 3u;
            if (bidx >= FLICKER_SPECTRUM_BINS) bidx = FLICKER_SPECTRUM_BINS - 1u;
            out->peak_bin = (fs_u8)bidx;
        }
    } else {
        out->detected = 0u;
        out->src_kind = (fs_u32)FLICKER_SRC_CLEAN;
    }

    (void)flicker_format_hud_string(out, out->hud_str, FLICKER_HUD_STR_CAP);
    return 1;
}

/* =========================================================================
 * 6. Compact 5x7 Bitmap Font & Porter-Duff UNDER RGBA4444 HUD Renderer
 *    Strictly clamped to y = 48..431 (0 px Sony bar overlap!)
 * ========================================================================= */
#define FS_G5(r0,r1,r2,r3,r4,r5,r6) ( \
    ((fs_u64)(r0)) | ((fs_u64)(r1)<<5u) | ((fs_u64)(r2)<<10u) | \
    ((fs_u64)(r3)<<15u) | ((fs_u64)(r4)<<20u) | ((fs_u64)(r5)<<25u) | ((fs_u64)(r6)<<30u))

static fs_u64 fs_glyph_35(fs_u8 ch) {
    if (ch >= (fs_u8)'a' && ch <= (fs_u8)'z') ch = (fs_u8)(ch - 32u);
    switch (ch) {
        case '0': return FS_G5(0x0E,0x11,0x13,0x15,0x19,0x11,0x0E);
        case '1': return FS_G5(0x04,0x0C,0x04,0x04,0x04,0x04,0x0E);
        case '2': return FS_G5(0x0E,0x11,0x01,0x06,0x08,0x10,0x1F);
        case '3': return FS_G5(0x0E,0x11,0x01,0x06,0x01,0x11,0x0E);
        case '4': return FS_G5(0x02,0x06,0x0A,0x12,0x1F,0x02,0x02);
        case '5': return FS_G5(0x1F,0x10,0x1E,0x01,0x01,0x11,0x0E);
        case '6': return FS_G5(0x06,0x08,0x10,0x1E,0x11,0x11,0x0E);
        case '7': return FS_G5(0x1F,0x01,0x02,0x04,0x08,0x08,0x08);
        case '8': return FS_G5(0x0E,0x11,0x11,0x0E,0x11,0x11,0x0E);
        case '9': return FS_G5(0x0E,0x11,0x11,0x0F,0x01,0x02,0x0C);
        case 'A': return FS_G5(0x0E,0x11,0x11,0x1F,0x11,0x11,0x11);
        case 'B': return FS_G5(0x1E,0x11,0x11,0x1E,0x11,0x11,0x1E);
        case 'C': return FS_G5(0x0E,0x11,0x10,0x10,0x10,0x11,0x0E);
        case 'D': return FS_G5(0x1E,0x11,0x11,0x11,0x11,0x11,0x1E);
        case 'E': return FS_G5(0x1F,0x10,0x10,0x1E,0x10,0x10,0x1F);
        case 'F': return FS_G5(0x1F,0x10,0x10,0x1E,0x10,0x10,0x10);
        case 'G': return FS_G5(0x0E,0x11,0x10,0x17,0x11,0x11,0x0F);
        case 'H': return FS_G5(0x11,0x11,0x11,0x1F,0x11,0x11,0x11);
        case 'I': return FS_G5(0x0E,0x04,0x04,0x04,0x04,0x04,0x0E);
        case 'K': return FS_G5(0x11,0x12,0x14,0x18,0x14,0x12,0x11);
        case 'L': return FS_G5(0x10,0x10,0x10,0x10,0x10,0x10,0x1F);
        case 'M': return FS_G5(0x11,0x1B,0x15,0x15,0x11,0x11,0x11);
        case 'N': return FS_G5(0x11,0x19,0x15,0x13,0x11,0x11,0x11);
        case 'O': return FS_G5(0x0E,0x11,0x11,0x11,0x11,0x11,0x0E);
        case 'P': return FS_G5(0x1E,0x11,0x11,0x1E,0x10,0x10,0x10);
        case 'R': return FS_G5(0x1E,0x11,0x11,0x1E,0x14,0x12,0x11);
        case 'S': return FS_G5(0x0F,0x10,0x10,0x0E,0x01,0x01,0x1E);
        case 'T': return FS_G5(0x1F,0x04,0x04,0x04,0x04,0x04,0x04);
        case 'U': return FS_G5(0x11,0x11,0x11,0x11,0x11,0x11,0x0E);
        case 'V': return FS_G5(0x11,0x11,0x11,0x11,0x11,0x0A,0x04);
        case 'W': return FS_G5(0x11,0x11,0x11,0x15,0x15,0x1B,0x11);
        case 'X': return FS_G5(0x11,0x11,0x0A,0x04,0x0A,0x11,0x11);
        case 'Y': return FS_G5(0x11,0x11,0x0A,0x04,0x04,0x04,0x04);
        case 'Z': return FS_G5(0x1F,0x01,0x02,0x04,0x08,0x10,0x1F);
        case '.': return FS_G5(0x00,0x00,0x00,0x00,0x00,0x06,0x06);
        case ':': return FS_G5(0x00,0x06,0x06,0x00,0x06,0x06,0x00);
        case '-': return FS_G5(0x00,0x00,0x00,0x1F,0x00,0x00,0x00);
        case '>': return FS_G5(0x08,0x04,0x02,0x01,0x02,0x04,0x08);
        case '/': return FS_G5(0x01,0x02,0x02,0x04,0x08,0x08,0x10);
        case '%': return FS_G5(0x19,0x1A,0x02,0x04,0x08,0x0B,0x13);
        case 0xB7u: /* Middle dot '·' */
            return FS_G5(0x00,0x00,0x06,0x06,0x00,0x00,0x00);
        default:
            return 0ULL;
    }
}

fs_u16 flicker_under_rgba4444(fs_u16 dst_hud, fs_u16 src_px) {
    fs_u32 sa = (fs_u32)(src_px & 0xFu);
    if (sa == 0u) return dst_hud;
    fs_u32 da = (fs_u32)(dst_hud & 0xFu);
    if (da == 0u) return src_px;
    if (da == 15u) return dst_hud; /* Preserve opaque Sony HUD glyphs 100% untouched */
    fs_u32 sr = (fs_u32)((src_px >> 12u) & 0xFu);
    fs_u32 sg = (fs_u32)((src_px >>  8u) & 0xFu);
    fs_u32 sb = (fs_u32)((src_px >>  4u) & 0xFu);
    fs_u32 dr = (fs_u32)((dst_hud >> 12u) & 0xFu);
    fs_u32 dg = (fs_u32)((dst_hud >>  8u) & 0xFu);
    fs_u32 db = (fs_u32)((dst_hud >>  4u) & 0xFu);
    fs_u32 inv_da = 15u - da;
    fs_u32 w_dst  = da * 15u;
    fs_u32 w_src  = sa * inv_da;
    fs_u32 oa_225 = w_dst + w_src;
    if (oa_225 == 0u) return 0u;
    fs_u32 half = oa_225 >> 1u;
    fs_u32 or4  = (dr * w_dst + sr * w_src + half) / oa_225;
    fs_u32 og4  = (dg * w_dst + sg * w_src + half) / oa_225;
    fs_u32 ob4  = (db * w_dst + sb * w_src + half) / oa_225;
    fs_u32 oa4  = (oa_225 + 7u) / 15u;
    if (or4 > 15u) or4 = 15u;
    if (og4 > 15u) og4 = 15u;
    if (ob4 > 15u) ob4 = 15u;
    if (oa4 > 15u) oa4 = 15u;
    return (fs_u16)((or4 << 12u) | (og4 << 8u) | (ob4 << 4u) | oa4);
}

static fs_u32 fs_under_abgr8888(fs_u32 dst_hud, fs_u16 src_px) {
    fs_u32 sa4 = (fs_u32)(src_px & 0xFu);
    if (sa4 == 0u) return dst_hud;
    fs_u32 da = (dst_hud >> 24u) & 0xFFu;
    if (da == 255u) return dst_hud;
    fs_u32 sr = ((fs_u32)((src_px >> 12u) & 0xFu)) * 17u;
    fs_u32 sg = ((fs_u32)((src_px >>  8u) & 0xFu)) * 17u;
    fs_u32 sb = ((fs_u32)((src_px >>  4u) & 0xFu)) * 17u;
    fs_u32 sa = sa4 * 17u;
    if (da == 0u) return (sa << 24u) | (sb << 16u) | (sg << 8u) | sr;
    fs_u32 dr = dst_hud & 0xFFu;
    fs_u32 dg = (dst_hud >> 8u)  & 0xFFu;
    fs_u32 db = (dst_hud >> 16u) & 0xFFu;
    fs_u32 inv_da = 255u - da;
    fs_u32 w_dst  = da * 255u;
    fs_u32 w_src  = sa * inv_da;
    fs_u32 out_a  = w_dst + w_src;
    if (out_a == 0u) return 0u;
    fs_u32 half = out_a >> 1u;
    fs_u32 or8  = (dr * w_dst + sr * w_src + half) / out_a;
    fs_u32 og8  = (dg * w_dst + sg * w_src + half) / out_a;
    fs_u32 ob8  = (db * w_dst + sb * w_src + half) / out_a;
    fs_u32 oa8  = (out_a + 127u) / 255u;
    if (or8 > 255u) or8 = 255u;
    if (og8 > 255u) og8 = 255u;
    if (ob8 > 255u) ob8 = 255u;
    if (oa8 > 255u) oa8 = 255u;
    return (oa8 << 24u) | (ob8 << 16u) | (og8 << 8u) | or8;
}

static fs_u32 fs_put_px(void *dst, fs_u32 bw, fs_u32 bh, fs_u32 rowpx, fs_u32 fmt,
                        fs_i32 x, fs_i32 y, fs_u16 px16) {
    if (x < 0 || y < 0 || (fs_u32)x >= bw || (fs_u32)y >= bh) return 0u;
    /* Hard safe-band clamp: 0 px on Sony top bar (y < 48) and bottom bar (y >= 432)! */
    fs_u32 top_lim = (bh >= 460u) ? FLICKER_OSD_SAFE_Y_MIN : 24u;
    fs_u32 bot_lim = (bh >= 460u) ? (bh - 48u) : (bh - 24u);
    if ((fs_u32)y < top_lim || (fs_u32)y >= bot_lim) return 0u;
    if (fmt == 1u) {
        fs_u16 *p = (fs_u16 *)dst + (fs_u32)y * rowpx + (fs_u32)x;
        *p = flicker_under_rgba4444(*p, px16);
        return 1u;
    } else if (fmt == 2u) {
        fs_u32 *p = (fs_u32 *)dst + (fs_u32)y * rowpx + (fs_u32)x;
        *p = fs_under_abgr8888(*p, px16);
        return 1u;
    }
    return 0u;
}

/* Decode UTF-8 ASCII + middle dot (0xC2 0xB7) into glyph codes */
static fs_u32 fs_decode_glyphs(const char *text, fs_u8 *out_codes, fs_u32 cap) {
    fs_u32 n = 0u;
    fs_u32 i = 0u;
    while (text[i] != '\0' && n < cap) {
        fs_u8 c = (fs_u8)text[i];
        if (c == 0xC2u && (fs_u8)text[i + 1u] == 0xB7u) {
            out_codes[n++] = 0xB7u;
            i += 2u;
        } else {
            out_codes[n++] = c;
            i += 1u;
        }
    }
    return n;
}

/* Test whether relative pixel (rx, ry) hits a lit 5x7 glyph pixel in decoded string `codes[0..ng-1]`. */
static int fs_text_hit(const fs_u8 *codes, fs_u32 ng, fs_u32 rx, fs_u32 ry) {
    if (ry >= 7u || ng == 0u) return 0;
    fs_u32 gi = rx / 6u;
    fs_u32 gc = rx % 6u;
    if (gi >= ng || gc >= 5u) return 0;
    fs_u64 g = fs_glyph_35(codes[gi]);
    if (g == 0ULL) return 0;
    fs_u32 rowbits = (fs_u32)((g >> (ry * 5u)) & 0x1Fu);
    return ((rowbits & (0x10u >> gc)) != 0u) ? 1 : 0;
}

fs_u32 flicker_render_hud_offbmp(
    void *dst,
    fs_u32 bw,
    fs_u32 bh,
    fs_u32 rowpx,
    fs_u32 fmt,
    const flicker_scan_result_t *res)
{
    if (!dst || !res || bw < 320u || bh < 240u || rowpx < bw || (fmt != 1u && fmt != 2u)) {
        return 0u;
    }

    /* Color palette (RGBA4444): Amber/Coral for detected flicker, Emerald for Clean */
    fs_u16 accent16 = 0x1ECFu; /* Emerald Green (clean) */
    fs_u16 glass16  = 0x111Du; /* Translucent Leica dark glass */
    fs_u16 border16 = 0x456Du; /* Subtle hairline frame */
    fs_u16 text16   = 0xFFFFu; /* Crisp white */
    fs_u16 sub16    = 0xBBCEu; /* Muted silver metadata */
    fs_u16 bar16    = 0x3ADCu; /* Spectral bar cyan-blue */
    fs_u16 peak16   = 0x1ECFu;

    if (res->detected) {
        if (res->src_kind == (fs_u32)FLICKER_SRC_LED_PWM) {
            accent16 = 0xF53Fu; /* Vivid Coral-Crimson LED PWM alert */
            peak16   = 0xF53Fu;
            border16 = 0x932Du;
            glass16  = 0x211Du;
        } else {
            accent16 = 0xFA2Fu; /* Warm Cinema Amber mains alert */
            peak16   = 0xFA2Fu;
            border16 = 0x851Du;
            glass16  = 0x210Du;
        }
    }

    /* Pre-decode text lines for single-pass Porter-Duff UNDER compositing! */
    const char *hud = (res->hud_str[0] != '\0') ? res->hud_str : "CLEAN \xc2\xb7 NO FLICKER";
    fs_u8 hud_codes[72];
    fs_u32 hud_ng = fs_decode_glyphs(hud, hud_codes, 72u);

    char sub[56];
    fs_u32 sp = 0u;
    if (res->readout_mode == (fs_u32)FLICKER_MODE_4K24P) {
        sp = fs_append_str(sub, sp, sizeof(sub), "4K24P ");
    } else if (res->readout_mode == (fs_u32)FLICKER_MODE_FF_4K60P) {
        sp = fs_append_str(sub, sp, sizeof(sub), "FF4K60 ");
    } else if (res->readout_mode == (fs_u32)FLICKER_MODE_1080P120P) {
        sp = fs_append_str(sub, sp, sizeof(sub), "1080P120 ");
    } else if (res->readout_mode == (fs_u32)FLICKER_MODE_6K30P) {
        sp = fs_append_str(sub, sp, sizeof(sub), "6K30P ");
    } else {
        sp = fs_append_str(sub, sp, sizeof(sub), "IMX710 ");
    }
    sp = fs_append_x10(sub, sp, sizeof(sub), (res->t_ro_us + 50u) / 100u);
    sp = fs_append_str(sub, sp, sizeof(sub), "MS  COH ");
    sp = fs_append_u32(sub, sp, sizeof(sub), (res->r2_permille + 5u) / 10u);
    sp = fs_append_str(sub, sp, sizeof(sub), "%  SNR ");
    sp = fs_append_x10(sub, sp, sizeof(sub), res->snr_x10);
    sp = fs_append_ch(sub, sp, sizeof(sub), 'X');
    (void)sp;

    fs_u8 sub_codes[56];
    fs_u32 sub_ng = fs_decode_glyphs(sub, sub_codes, 56u);

    fs_u8 lbl_scale_codes[8];
    fs_u32 lbl_scale_ng = fs_decode_glyphs("50-1K", lbl_scale_codes, 8u);
    fs_u8 lbl_state_codes[8];
    fs_u32 lbl_state_ng = fs_decode_glyphs(res->detected ? "LOCK" : "SAFE", lbl_state_codes, 8u);

    /* Docked compact anti-flicker panel strictly inside y = 354..421 (0 px on y >= 432!) */
    fs_u32 panel_w = 340u;
    if (panel_w > bw - 24u) panel_w = bw - 24u;
    fs_u32 panel_h = 68u;
    fs_u32 px0 = (bw - panel_w) / 2u;
    fs_u32 py0 = (bh >= 460u) ? (bh - 126u) : (bh - 94u); /* y = 354..421 on 640x480 */

    fs_u32 sp_dx0 = 12u;
    fs_u32 sp_dy0 = 34u;
    fs_u32 sp_h   = 22u;
    fs_u32 bar_w  = (panel_w >= 316u) ? 4u : 3u;
    fs_u32 sp_w   = FLICKER_SPECTRUM_BINS * bar_w;

    /* Precompute bar pixel heights for all 64 spectrum bins */
    fs_u8 bar_h_px[FLICKER_SPECTRUM_BINS];
    for (fs_u32 b = 0u; b < FLICKER_SPECTRUM_BINS; b++) {
        fs_u32 mag = (fs_u32)res->spectrum[b];
        fs_u32 hpx = (mag * (sp_h - 2u) + 127u) / 255u;
        if (hpx == 0u && mag > 8u) hpx = 1u;
        bar_h_px[b] = (fs_u8)hpx;
    }

    fs_u32 written = 0u;

    /* Single-pass pixel compositor: each pixel written ONCE via Porter-Duff UNDER Sony HUD! */
    for (fs_u32 dy = 0u; dy < panel_h; dy++) {
        for (fs_u32 dx = 0u; dx < panel_w; dx++) {
            /* Crisp 1 px chamfered corners */
            if ((dy == 0u || dy == panel_h - 1u) && (dx == 0u || dx == panel_w - 1u)) continue;

            fs_u16 col = glass16;
            if (dx <= 3u && dy > 0u && dy < panel_h - 1u) {
                col = accent16;
            } else if (dy == 0u || dy == panel_h - 1u || dx == 0u || dx == panel_w - 1u) {
                col = border16;
            } else if (dy >= 8u && dy < 15u && dx >= 12u &&
                       fs_text_hit(hud_codes, hud_ng, dx - 12u, dy - 8u)) {
                col = text16;
            } else if (dy >= 21u && dy < 28u && dx >= 12u &&
                       fs_text_hit(sub_codes, sub_ng, dx - 12u, dy - 21u)) {
                col = sub16;
            } else if (dy >= sp_dy0 && dy < sp_dy0 + sp_h &&
                       dx >= sp_dx0 && dx < sp_dx0 + sp_w) {
                fs_u32 sry = dy - sp_dy0;
                fs_u32 srx = dx - sp_dx0;
                if (sry == sp_h - 1u) {
                    col = 0x567Du; /* Spectrum baseline rule */
                } else {
                    col = 0x001Cu; /* Dark spectrum trough */
                    fs_u32 bin = srx / bar_w;
                    fs_u32 bx  = srx % bar_w;
                    if (bin < FLICKER_SPECTRUM_BINS && bx + 1u < bar_w) {
                        fs_u32 from_bot = (sp_h - 2u) - sry;
                        if (from_bot < (fs_u32)bar_h_px[bin]) {
                            int is_pk = (res->detected && bin == (fs_u32)res->peak_bin);
                            col = is_pk ? peak16 : bar16;
                        }
                    }
                }
            } else if (dy >= sp_dy0 + 2u && dy < sp_dy0 + 9u &&
                       dx >= sp_dx0 + sp_w + 6u &&
                       fs_text_hit(lbl_scale_codes, lbl_scale_ng, dx - (sp_dx0 + sp_w + 6u), dy - (sp_dy0 + 2u))) {
                col = sub16;
            } else if (dy >= sp_dy0 + 13u && dy < sp_dy0 + 20u &&
                       dx >= sp_dx0 + sp_w + 6u &&
                       fs_text_hit(lbl_state_codes, lbl_state_ng, dx - (sp_dx0 + sp_w + 6u), dy - (sp_dy0 + 13u))) {
                col = accent16;
            }

            written += fs_put_px(dst, bw, bh, rowpx, fmt,
                                 (fs_i32)(px0 + dx), (fs_i32)(py0 + dy), col);
        }
    }

    return written;
}
