/*
 * pro_audio_dsp.c — Pure Fixed-Point Audio DSP, 1 kHz -20 dBFS Calibration Generator,
 *                   SMPTE ST 12-1 80-Bit Manchester Bi-Phase Mark LTC Modulator,
 *                   and Porter-Duff UNDER Broadcast OSD Renderer (`pro_audio_lab_c2_v1`).
 *
 * Target: Sony ILCE-7CM2 (a7C II, Ver. 2.01) — ARMv8.0-A Cortex-A53
 * Invariants:
 *   - 0 floating-point arithmetic, 0 FP/SIMD regs, 0 ADRP, 0 ARMv8.1 LSE, 0 libc heap!
 *   - 0 px overlap with Sony bottom bar (y >= 432) or top strip (y < 42)!
 */
#include "pro_audio_lab_core.h"

/* =========================================================================
 * 1. Pure Fixed-Point Math: Integer sqrt & Q16 log2 -> dBFS (0 FP-arith!)
 * ========================================================================= */

/* 65-entry log2(1 + i/64) * 65536 LUT (exact to < 0.003 dB with linear interp) */
static const au_u32 k_aud_log2_q16[65] = {
        0u,  1466u,  2909u,  4331u,  5732u,  7112u,  8473u,  9814u,
    11136u, 12440u, 13727u, 14996u, 16248u, 17484u, 18704u, 19909u,
    21098u, 22272u, 23433u, 24579u, 25711u, 26830u, 27936u, 29029u,
    30109u, 31178u, 32234u, 33279u, 34312u, 35334u, 36346u, 37346u,
    38336u, 39316u, 40286u, 41246u, 42196u, 43137u, 44068u, 44990u,
    45904u, 46809u, 47705u, 48593u, 49472u, 50344u, 51207u, 52063u,
    52911u, 53751u, 54584u, 55410u, 56229u, 57040u, 57845u, 58643u,
    59434u, 60219u, 60997u, 61769u, 62534u, 63294u, 64047u, 64794u,
    65536u
};

/* Exact 48-sample 1000 Hz sine @ 48 kHz calibrated to -20.0005 dBFS RMS (peak = 4634, RMS = 3276.60) */
static const au_i16 k_aud_cal_1khz_lut[AUD_CAL_PERIOD_SAMPLES] = {
        0,   605,  1199,  1773,  2317,  2821,  3277,  3676,
     4013,  4281,  4476,  4594,  4634,  4594,  4476,  4281,
     4013,  3676,  3277,  2821,  2317,  1773,  1199,   605,
        0,  -605, -1199, -1773, -2317, -2821, -3277, -3676,
    -4013, -4281, -4476, -4594, -4634, -4594, -4476, -4281,
    -4013, -3676, -3277, -2821, -2317, -1773, -1199,  -605
};

/* Compact 5x7 uppercase + digit + audio punctuation bitmap font (0 ADRP, freestanding) */
static const au_u8 k_aud_font5x7[46][7] = {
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
    { 0x00, 0x00, 0x00, 0x00, 0x00, 0x06, 0x06 }, /* 37: '.' */
    { 0x00, 0x06, 0x06, 0x00, 0x06, 0x06, 0x00 }, /* 38: ':' */
    { 0x01, 0x02, 0x02, 0x04, 0x08, 0x08, 0x10 }, /* 39: '/' */
    { 0x00, 0x00, 0x00, 0x1F, 0x00, 0x00, 0x00 }, /* 40: '-' */
    { 0x00, 0x04, 0x04, 0x1F, 0x04, 0x04, 0x00 }, /* 41: '+' */
    { 0x00, 0x00, 0x06, 0x06, 0x00, 0x00, 0x00 }, /* 42: '*' / middle dot */
    { 0x19, 0x1A, 0x02, 0x04, 0x08, 0x0B, 0x13 }, /* 43: '%' */
    { 0x04, 0x04, 0x04, 0x04, 0x04, 0x00, 0x04 }, /* 44: '!' */
    { 0x04, 0x04, 0x04, 0x04, 0x04, 0x04, 0x04 }  /* 45: '|' */
};

au_u32 aud_isqrt64(au_u64 x) {
    if (x == 0ULL) return 0u;
    au_u64 res = 0ULL;
    au_u64 bit = 1ULL << 62u;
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
    return (au_u32)res;
}

au_i32 aud_linear_to_dbfs_x10(au_u32 amp) {
    if (amp == 0u) return AUD_DB_MIN_X10;
    if (amp >= 32768u) return AUD_DB_MAX_X10;

    au_u32 msb = 31u - (au_u32)__builtin_clz(amp);
    au_u32 m = amp << (15u - msb); /* Normalized [32768..65535] */
    au_u32 d = m - 32768u;
    au_u32 idx = d >> 9u;
    au_u32 frac = d & 511u;
    au_u32 lo = k_aud_log2_q16[idx];
    au_u32 hi = k_aud_log2_q16[idx + 1u];
    au_u32 frac_log2 = lo + (((hi - lo) * frac + 256u) >> 9u);
    au_u32 log2_q16 = (msb << 16u) + frac_log2;
    au_u32 diff_q16 = (15u << 16u) - log2_q16;

    /* 20 / log2(10) * 10 * 65536 = 60.2059991328 * 65536 = 3945660 */
    au_u64 prod = (au_u64)diff_q16 * 3945660ULL + (1ULL << 31u);
    au_u32 neg_x10 = (au_u32)(prod >> 32u);
    if (neg_x10 > (au_u32)(-AUD_DB_MIN_X10)) neg_x10 = (au_u32)(-AUD_DB_MIN_X10);
    return -(au_i32)neg_x10;
}

/* =========================================================================
 * 2. Ballistic Peak-Hold VU, Stereo Phase Correlation & Oscilloscope Engine
 * ========================================================================= */

void aud_meter_init(aud_meter_state_t *st) {
    if (!st) return;
    st->valid = 1u;
    st->src_status = AUD_SRC_SILENCE;
    for (au_u32 ch = 0u; ch < 2u; ++ch) {
        st->rms_db_x10[ch]       = AUD_DB_MIN_X10;
        st->inst_peak_db_x10[ch] = AUD_DB_MIN_X10;
        st->peak_hold_db_x10[ch] = AUD_DB_MIN_X10;
        st->peak_hold_ticks[ch]  = 0u;
        st->clip_latch[ch]       = 0u;
    }
    st->phase_corr_q10  = 0;
    st->phase_alert     = 0u;
    st->seq             = 0u;
    st->safety_dsp_mode = 0u;
}

void aud_meter_reset_clip(aud_meter_state_t *st) {
    if (!st) return;
    st->clip_latch[0] = 0u;
    st->clip_latch[1] = 0u;
}

void aud_scope_init(aud_scope_ring_t *ring) {
    if (!ring) return;
    for (au_u32 ch = 0u; ch < 2u; ++ch) {
        for (au_u32 i = 0u; i < AUD_SCOPE_COLS; ++i) {
            ring->env_min[ch][i] = 0;
            ring->env_max[ch][i] = 0;
        }
    }
    ring->head   = 0u;
    ring->filled = 0u;
}

void aud_meter_process_s16_stereo(
    aud_meter_state_t *st,
    aud_scope_ring_t *ring,
    const au_i16 *pcm_lr,
    au_u32 n_frames,
    au_u32 src_status)
{
    if (!st) return;

    au_u64 sum_sq[2] = { 0ULL, 0ULL };
    au_i64 dot_lr = 0LL;
    au_u32 peak_amp[2] = { 0u, 0u };
    au_i32 s_min[2] = { 32767, 32767 };
    au_i32 s_max[2] = { -32768, -32768 };

    if (pcm_lr && n_frames > 0u) {
        for (au_u32 i = 0u; i < n_frames; ++i) {
            au_i32 l = (au_i32)pcm_lr[i * 2u + 0u];
            au_i32 r = (au_i32)pcm_lr[i * 2u + 1u];

            au_u32 al = (l < 0) ? (au_u32)(-l) : (au_u32)l;
            au_u32 ar = (r < 0) ? (au_u32)(-r) : (au_u32)r;
            if (al > peak_amp[0]) peak_amp[0] = al;
            if (ar > peak_amp[1]) peak_amp[1] = ar;

            if (l < s_min[0]) s_min[0] = l;
            if (l > s_max[0]) s_max[0] = l;
            if (r < s_min[1]) s_min[1] = r;
            if (r > s_max[1]) s_max[1] = r;

            sum_sq[0] += (au_u64)((au_i64)l * (au_i64)l);
            sum_sq[1] += (au_u64)((au_i64)r * (au_i64)r);
            dot_lr    += (au_i64)l * (au_i64)r;
        }
    } else {
        s_min[0] = s_max[0] = 0;
        s_min[1] = s_max[1] = 0;
    }

    for (au_u32 ch = 0u; ch < 2u; ++ch) {
        au_u32 rms_amp = (n_frames > 0u) ? aud_isqrt64(sum_sq[ch] / (au_u64)n_frames) : 0u;
        au_i32 target_vu = aud_linear_to_dbfs_x10(rms_amp);
        au_i32 inst_pk   = aud_linear_to_dbfs_x10(peak_amp[ch]);

        /* Ballistic VU smoothing: crisp attack (3/4), natural broadcast release (-1.2 dB/tick) */
        au_i32 cur_vu = st->rms_db_x10[ch];
        if (target_vu >= cur_vu) {
            au_i32 delta = target_vu - cur_vu;
            cur_vu += (delta * 3 + 3) / 4;
            if (cur_vu > target_vu) cur_vu = target_vu;
        } else {
            cur_vu -= 12;
            if (cur_vu < target_vu) cur_vu = target_vu;
        }
        if (cur_vu < AUD_DB_MIN_X10) cur_vu = AUD_DB_MIN_X10;
        if (cur_vu > AUD_DB_MAX_X10) cur_vu = AUD_DB_MAX_X10;
        st->rms_db_x10[ch]       = cur_vu;
        st->inst_peak_db_x10[ch] = inst_pk;

        /* PPM peak-hold cursor with hold timer and smooth decay */
        if (inst_pk >= st->peak_hold_db_x10[ch]) {
            st->peak_hold_db_x10[ch] = inst_pk;
            st->peak_hold_ticks[ch]  = AUD_PPM_HOLD_TICKS;
        } else if (st->peak_hold_ticks[ch] > 0u) {
            st->peak_hold_ticks[ch]--;
        } else {
            au_i32 dec = st->peak_hold_db_x10[ch] - AUD_PPM_DECAY_X10;
            if (dec < cur_vu) dec = cur_vu;
            if (dec < AUD_DB_MIN_X10) dec = AUD_DB_MIN_X10;
            st->peak_hold_db_x10[ch] = dec;
        }

        /* Persistent digital CLIP! latch */
        if (peak_amp[ch] >= AUD_CLIP_THRESH_AMP) {
            st->clip_latch[ch] = 1u;
        }
    }

    /* Fixed-point L/R Stereo Phase Correlation: (L . R) / (sqrt(L^2) * sqrt(R^2)) in [-1000..+1000] */
    au_u32 norm_l = aud_isqrt64(sum_sq[0]);
    au_u32 norm_r = aud_isqrt64(sum_sq[1]);
    au_u32 rms_l_chk = (n_frames > 0u) ? aud_isqrt64(sum_sq[0] / (au_u64)n_frames) : 0u;
    au_u32 rms_r_chk = (n_frames > 0u) ? aud_isqrt64(sum_sq[1] / (au_u64)n_frames) : 0u;

    au_i32 corr = 0;
    if (norm_l > 0u && norm_r > 0u && rms_l_chk >= AUD_PHASE_SILENCE_RMS && rms_r_chk >= AUD_PHASE_SILENCE_RMS) {
        au_u64 denom = (au_u64)norm_l * (au_u64)norm_r;
        if (denom > 0ULL) {
            au_u64 abs_dot = (dot_lr < 0LL) ? (au_u64)(-dot_lr) : (au_u64)dot_lr;
            /* Avoid u64 overflow on long blocks by scaling down if needed */
            while (abs_dot > (0xFFFFFFFFFFFFFFFFULL / 1000ULL) && denom >= 2ULL) {
                abs_dot >>= 1u;
                denom   >>= 1u;
            }
            au_u64 mag = (abs_dot * 1000ULL + (denom >> 1u)) / denom;
            if (mag > 1000ULL) mag = 1000ULL;
            corr = (dot_lr < 0LL) ? -(au_i32)mag : (au_i32)mag;
        }
    }
    st->phase_corr_q10 = corr;
    st->phase_alert    = (corr < AUD_PHASE_ALERT_MAX) ? 1u : 0u;
    st->src_status     = src_status;
    st->valid          = 1u;
    st->seq            = st->seq + 1u;

    /* Push envelope min/max column into scrolling oscilloscope ring */
    if (ring) {
        au_u32 col = ring->head % AUD_SCOPE_COLS;
        for (au_u32 ch = 0u; ch < 2u; ++ch) {
            au_i32 mn = s_min[ch] >> 8;
            au_i32 mx = s_max[ch] >> 8;
            if (mn < -127) mn = -127;
            if (mn >  127) mn =  127;
            if (mx < -127) mx = -127;
            if (mx >  127) mx =  127;
            ring->env_min[ch][col] = (au_i8)mn;
            ring->env_max[ch][col] = (au_i8)mx;
        }
        ring->head = (col + 1u) % AUD_SCOPE_COLS;
        if (ring->filled < AUD_SCOPE_COLS) ring->filled++;
    }
}

/* Perceptual 0..16 CP step -> signed oscilloscope envelope half-height (0..127) */
static const au_u8 k_aud_cp_scope_amp[17] = {
    0u, 6u, 10u, 14u, 19u, 25u, 32u, 40u,
    49u, 59u, 70u, 82u, 94u, 106u, 116u, 122u, 127u
};

void aud_meter_process_cp_levels(
    aud_meter_state_t *st,
    aud_scope_ring_t *ring,
    au_u32 lvl_l,
    au_u32 lvl_r,
    au_u32 pk_l,
    au_u32 pk_r,
    au_u32 src_status)
{
    if (!st) return;
    if (lvl_l > 16u) lvl_l = 16u;
    if (lvl_r > 16u) lvl_r = 16u;
    if (pk_l  > 16u) pk_l  = 16u;
    if (pk_r  > 16u) pk_r  = 16u;

    au_u32 lv[2] = { lvl_l, lvl_r };
    au_u32 pk[2] = { pk_l,  pk_r  };
    au_u32 env_step[2] = { 0u, 0u };

    for (au_u32 ch = 0u; ch < 2u; ++ch) {
        au_u32 cur_lv = lv[ch];
        au_u32 cur_pk = (pk[ch] > cur_lv) ? pk[ch] : cur_lv;
        env_step[ch] = cur_pk;

        au_i32 target_vu = AUD_DB_MIN_X10 + (au_i32)(cur_lv * 30u);
        au_i32 inst_pk   = AUD_DB_MIN_X10 + (au_i32)(cur_pk * 30u);
        if (target_vu > AUD_DB_MAX_X10) target_vu = AUD_DB_MAX_X10;
        if (inst_pk   > AUD_DB_MAX_X10) inst_pk   = AUD_DB_MAX_X10;

        /* Same smooth ballistic VU + PPM peak-hold dynamics as PCM path */
        au_i32 cur_vu = st->rms_db_x10[ch];
        if (target_vu >= cur_vu) {
            au_i32 delta = target_vu - cur_vu;
            cur_vu += (delta * 3 + 3) / 4;
            if (cur_vu > target_vu) cur_vu = target_vu;
        } else {
            cur_vu -= 12;
            if (cur_vu < target_vu) cur_vu = target_vu;
        }
        if (cur_vu < AUD_DB_MIN_X10) cur_vu = AUD_DB_MIN_X10;
        if (cur_vu > AUD_DB_MAX_X10) cur_vu = AUD_DB_MAX_X10;
        st->rms_db_x10[ch]       = cur_vu;
        st->inst_peak_db_x10[ch] = inst_pk;

        if (inst_pk >= st->peak_hold_db_x10[ch]) {
            st->peak_hold_db_x10[ch] = inst_pk;
            st->peak_hold_ticks[ch]  = AUD_PPM_HOLD_TICKS;
        } else if (st->peak_hold_ticks[ch] > 0u) {
            st->peak_hold_ticks[ch]--;
        } else {
            au_i32 dec = st->peak_hold_db_x10[ch] - AUD_PPM_DECAY_X10;
            if (dec < cur_vu) dec = cur_vu;
            if (dec < AUD_DB_MIN_X10) dec = AUD_DB_MIN_X10;
            st->peak_hold_db_x10[ch] = dec;
        }

        if (cur_lv >= 16u || cur_pk >= 16u) {
            st->clip_latch[ch] = 1u;
        }
    }

    /* Scalar CP peak detect carries L/R amplitude balance (never negative polarity -> 0 false PHASE! alerts) */
    au_u32 mx = (env_step[0] >= env_step[1]) ? env_step[0] : env_step[1];
    au_u32 mn = (env_step[0] <= env_step[1]) ? env_step[0] : env_step[1];
    st->phase_corr_q10 = (mx > 0u) ? (au_i32)((mn * 1000u + (mx >> 1u)) / mx) : 0;
    st->phase_alert    = 0u;
    st->src_status     = src_status;
    st->valid          = 1u;
    st->seq            = st->seq + 1u;

    if (ring) {
        au_u32 col = ring->head % AUD_SCOPE_COLS;
        for (au_u32 ch = 0u; ch < 2u; ++ch) {
            au_i32 amp = (au_i32)k_aud_cp_scope_amp[env_step[ch]];
            ring->env_min[ch][col] = (au_i8)(-amp);
            ring->env_max[ch][col] = (au_i8)(amp);
        }
        ring->head = (col + 1u) % AUD_SCOPE_COLS;
        if (ring->filled < AUD_SCOPE_COLS) ring->filled++;
    }
}

/* =========================================================================
 * 3. RIFF/WAVE Header + Bit-Exact 1 kHz -20.0 dBFS Calibration Generator
 * ========================================================================= */

static inline void aud_wr_u16_le(au_u8 *p, au_u16 v) {
    p[0] = (au_u8)(v & 0xFFu);
    p[1] = (au_u8)((v >> 8u) & 0xFFu);
}

static inline void aud_wr_u32_le(au_u8 *p, au_u32 v) {
    p[0] = (au_u8)(v & 0xFFu);
    p[1] = (au_u8)((v >> 8u) & 0xFFu);
    p[2] = (au_u8)((v >> 16u) & 0xFFu);
    p[3] = (au_u8)((v >> 24u) & 0xFFu);
}

void aud_write_wav_header(au_u8 hdr44[44], au_u32 sample_rate, au_u16 channels, au_u32 data_bytes) {
    if (!hdr44) return;
    au_u16 bits_per_sample = 16u;
    au_u16 block_align = (au_u16)(channels * (bits_per_sample / 8u));
    au_u32 byte_rate = sample_rate * (au_u32)block_align;

    hdr44[0] = 'R'; hdr44[1] = 'I'; hdr44[2] = 'F'; hdr44[3] = 'F';
    aud_wr_u32_le(hdr44 + 4u, 36u + data_bytes);
    hdr44[8] = 'W'; hdr44[9] = 'A'; hdr44[10] = 'V'; hdr44[11] = 'E';

    hdr44[12] = 'f'; hdr44[13] = 'm'; hdr44[14] = 't'; hdr44[15] = ' ';
    aud_wr_u32_le(hdr44 + 16u, 16u);
    aud_wr_u16_le(hdr44 + 20u, 1u); /* PCM */
    aud_wr_u16_le(hdr44 + 22u, channels);
    aud_wr_u32_le(hdr44 + 24u, sample_rate);
    aud_wr_u32_le(hdr44 + 28u, byte_rate);
    aud_wr_u16_le(hdr44 + 32u, block_align);
    aud_wr_u16_le(hdr44 + 34u, bits_per_sample);

    hdr44[36] = 'd'; hdr44[37] = 'a'; hdr44[38] = 't'; hdr44[39] = 'a';
    aud_wr_u32_le(hdr44 + 40u, data_bytes);
}

void aud_cal_1khz_fill_stereo(au_i16 *out_lr, au_u32 n_frames, au_u32 *phase_idx) {
    if (!out_lr || !phase_idx) return;
    au_u32 ph = (*phase_idx) % AUD_CAL_PERIOD_SAMPLES;
    for (au_u32 i = 0u; i < n_frames; ++i) {
        au_i16 s = k_aud_cal_1khz_lut[ph];
        out_lr[i * 2u + 0u] = s;
        out_lr[i * 2u + 1u] = s;
        ph++;
        if (ph >= AUD_CAL_PERIOD_SAMPLES) ph = 0u;
    }
    *phase_idx = ph;
}

/* =========================================================================
 * 4. Standards-Compliant SMPTE ST 12-1 80-Bit Manchester Bi-Phase Mark LTC
 * ========================================================================= */

au_u32 aud_fps_nominal(au_u32 fps_mode) {
    if (fps_mode == (au_u32)AUD_FPS_25) return 25u;
    if (fps_mode == (au_u32)AUD_FPS_2997) return 30u;
    return 24u; /* AUD_FPS_23976 */
}

au_u32 aud_ltc_clip_frame_count(au_u32 fps_mode, au_u32 duration_sec) {
    return aud_fps_nominal(fps_mode) * duration_sec;
}

void aud_smpte_tc_increment(aud_smpte_tc_t *tc) {
    if (!tc) return;
    au_u32 max_f = aud_fps_nominal(tc->fps_mode);
    tc->ff++;
    if (tc->ff >= max_f) {
        tc->ff = 0u;
        tc->ss++;
        if (tc->ss >= 60u) {
            tc->ss = 0u;
            tc->mm++;
            if (tc->mm >= 60u) {
                tc->mm = 0u;
                tc->hh++;
                if (tc->hh >= 24u) tc->hh = 0u;
            }
            /* SMPTE ST 12-1 29.97 Drop-Frame rule: skip frames 00 & 01 at start of
             * every minute EXCEPT every 10th minute (00, 10, 20, 30, 40, 50). */
            if (tc->drop_frame && tc->fps_mode == (au_u32)AUD_FPS_2997 && (tc->mm % 10u) != 0u) {
                tc->ff = 2u;
            }
        }
    }
}

void aud_smpte_decode_sony_ram(au_u32 w0, au_u32 w1, au_u32 w2, au_u32 w3,
                               au_u32 fps_mode, aud_smpte_tc_t *out_tc) {
    if (!out_tc) return;
    au_u32 max_f = aud_fps_nominal(fps_mode);
    au_u32 hh = 1u, mm = 0u, ss = 0u, ff = 0u;
    au_u8 df = 0u;

    if (w0 <= 23u && w1 <= 59u && w2 <= 59u && w3 < max_f && (w0 | w1 | w2 | w3) != 0u) {
        hh = w0; mm = w1; ss = w2; ff = w3;
    } else if (w0 != 0u) {
        au_u32 b0 = (w0 >>  0u) & 0xFFu;
        au_u32 b1 = (w0 >>  8u) & 0xFFu;
        au_u32 b2 = (w0 >> 16u) & 0xFFu;
        au_u32 b3 = (w0 >> 24u) & 0xFFu;
        au_u32 n0h = b3 >> 4u, n0l = b3 & 0xFu;
        au_u32 n1h = b2 >> 4u, n1l = b2 & 0xFu;
        au_u32 n2h = b1 >> 4u, n2l = b1 & 0xFu;
        au_u32 n3h = b0 >> 4u, n3l = b0 & 0xFu;
        if (n0h <= 2u && n0l <= 9u && n1h <= 5u && n1l <= 9u &&
            n2h <= 5u && n2l <= 9u && n3h <= 5u && n3l <= 9u && b3 <= 0x23u) {
            au_u32 chh = n0h * 10u + n0l;
            au_u32 cmm = n1h * 10u + n1l;
            au_u32 css = n2h * 10u + n2l;
            au_u32 cff = n3h * 10u + n3l;
            if (chh <= 23u && cmm <= 59u && css <= 59u && cff < max_f) {
                hh = chh; mm = cmm; ss = css; ff = cff;
            }
        } else if (b0 <= 23u && b1 <= 59u && b2 <= 59u && b3 < max_f) {
            hh = b0; mm = b1; ss = b2; ff = b3;
        }
        if ((w1 & 1u) != 0u && w2 == 0u && w3 == 0u && fps_mode == (au_u32)AUD_FPS_2997) {
            df = 1u;
        }
    }

    out_tc->hh         = (au_u8)hh;
    out_tc->mm         = (au_u8)mm;
    out_tc->ss         = (au_u8)ss;
    out_tc->ff         = (au_u8)ff;
    out_tc->fps_mode   = (au_u8)fps_mode;
    out_tc->drop_frame = df;
    out_tc->pad[0]     = 0u;
    out_tc->pad[1]     = 0u;
}

void aud_ltc_pack_frame_80(const aud_smpte_tc_t *tc, au_u8 bits80[80]) {
    if (!tc || !bits80) return;
    for (au_u32 i = 0u; i < 80u; ++i) bits80[i] = 0u;

    au_u32 max_f = aud_fps_nominal(tc->fps_mode);
    au_u32 ff = (tc->ff < max_f) ? tc->ff : 0u;
    au_u32 ss = (tc->ss < 60u)   ? tc->ss : 0u;
    au_u32 mm = (tc->mm < 60u)   ? tc->mm : 0u;
    au_u32 hh = (tc->hh < 24u)   ? tc->hh : 0u;

    au_u32 f_u = ff % 10u, f_t = ff / 10u;
    au_u32 s_u = ss % 10u, s_t = ss / 10u;
    au_u32 m_u = mm % 10u, m_t = mm / 10u;
    au_u32 h_u = hh % 10u, h_t = hh / 10u;

    /* Bits 0..3: Frame units (BCD, LSB first) */
    bits80[0] = (au_u8)((f_u >> 0u) & 1u);
    bits80[1] = (au_u8)((f_u >> 1u) & 1u);
    bits80[2] = (au_u8)((f_u >> 2u) & 1u);
    bits80[3] = (au_u8)((f_u >> 3u) & 1u);

    /* Bits 8..9: Frame tens (0..2) */
    bits80[8] = (au_u8)((f_t >> 0u) & 1u);
    bits80[9] = (au_u8)((f_t >> 1u) & 1u);

    /* Bit 10: Drop-frame flag */
    bits80[10] = (tc->drop_frame && tc->fps_mode == (au_u32)AUD_FPS_2997) ? 1u : 0u;

    /* Bits 16..19: Seconds units */
    bits80[16] = (au_u8)((s_u >> 0u) & 1u);
    bits80[17] = (au_u8)((s_u >> 1u) & 1u);
    bits80[18] = (au_u8)((s_u >> 2u) & 1u);
    bits80[19] = (au_u8)((s_u >> 3u) & 1u);

    /* Bits 24..26: Seconds tens (0..5) */
    bits80[24] = (au_u8)((s_t >> 0u) & 1u);
    bits80[25] = (au_u8)((s_t >> 1u) & 1u);
    bits80[26] = (au_u8)((s_t >> 2u) & 1u);

    /* Bits 32..35: Minutes units */
    bits80[32] = (au_u8)((m_u >> 0u) & 1u);
    bits80[33] = (au_u8)((m_u >> 1u) & 1u);
    bits80[34] = (au_u8)((m_u >> 2u) & 1u);
    bits80[35] = (au_u8)((m_u >> 3u) & 1u);

    /* Bits 40..42: Minutes tens (0..5) */
    bits80[40] = (au_u8)((m_t >> 0u) & 1u);
    bits80[41] = (au_u8)((m_t >> 1u) & 1u);
    bits80[42] = (au_u8)((m_t >> 2u) & 1u);

    /* Bits 48..51: Hours units */
    bits80[48] = (au_u8)((h_u >> 0u) & 1u);
    bits80[49] = (au_u8)((h_u >> 1u) & 1u);
    bits80[50] = (au_u8)((h_u >> 2u) & 1u);
    bits80[51] = (au_u8)((h_u >> 3u) & 1u);

    /* Bits 56..57: Hours tens (0..2) */
    bits80[56] = (au_u8)((h_t >> 0u) & 1u);
    bits80[57] = (au_u8)((h_t >> 1u) & 1u);

    /* Bits 64..79: Exact SMPTE ST 12-1 16-bit sync word 0xBFFC = 0011 1111 1111 1101 */
    for (au_u32 k = 0u; k < 16u; ++k) {
        bits80[64u + k] = (au_u8)((AUD_LTC_SYNC_WORD >> k) & 1u);
    }

    /* SMPTE ST 12-1 Bi-Phase Mark Polarity Correction Bit:
     *   - Bit 59 for 25 fps (EBU)
     *   - Bit 27 for 23.976 / 29.97 fps (SMPTE)
     * Guarantees EVEN total '1' bits (and EVEN '0' bits / EVEN transitions) per 80-bit frame! */
    au_u32 parity_bit = (tc->fps_mode == (au_u32)AUD_FPS_25) ? 59u : 27u;
    au_u32 ones = 0u;
    for (au_u32 i = 0u; i < 80u; ++i) ones += bits80[i];
    if ((ones & 1u) != 0u) {
        bits80[parity_bit] = 1u;
    }
}

void aud_ltc_mod_init(aud_ltc_mod_t *mod, au_u32 fps_mode) {
    if (!mod) return;
    mod->polarity   = 1;
    mod->pad0       = 0u;
    mod->acc_num    = 0u;
    mod->fps_mode   = fps_mode;
    mod->frames_gen = 0u;
}

static inline void aud_ltc_halfbit_ratio(au_u32 fps_mode, au_u32 *out_num, au_u32 *out_den) {
    if (fps_mode == (au_u32)AUD_FPS_25) {
        /* 48000 / (25 * 160) = 12 / 1 exact */
        *out_num = 12u; *out_den = 1u;
    } else if (fps_mode == (au_u32)AUD_FPS_2997) {
        /* 48000 * 1001 / (30000 * 160) = 1001 / 100 exact (1601.6 samples/frame) */
        *out_num = 1001u; *out_den = 100u;
    } else {
        /* 23.976: 48000 * 1001 / (24000 * 160) = 1001 / 80 exact (2002 samples/frame) */
        *out_num = 1001u; *out_den = 80u;
    }
}

au_u32 aud_ltc_modulate_frame(aud_ltc_mod_t *mod, const au_u8 bits80[80], au_i16 *out_mono, au_u32 out_cap) {
    if (!mod || !bits80 || !out_mono || out_cap == 0u) return 0u;
    au_u32 hb_num = 1001u, hb_den = 80u;
    aud_ltc_halfbit_ratio(mod->fps_mode, &hb_num, &hb_den);

    au_u32 pos = 0u;
    for (au_u32 b = 0u; b < 80u; ++b) {
        /* Mandatory transition at start of EVERY bit cell */
        mod->polarity = (au_i16)(-mod->polarity);
        au_i16 lv0 = (au_i16)(mod->polarity * AUD_LTC_AMPLITUDE);

        mod->acc_num += hb_num;
        au_u32 n0 = mod->acc_num / hb_den;
        mod->acc_num %= hb_den;

        for (au_u32 s = 0u; s < n0 && pos < out_cap; ++s) {
            /* 1-sample midpoint 0 gives clean ~41.7 us SMPTE rise time */
            out_mono[pos++] = (s == 0u) ? 0 : lv0;
        }

        /* Bit == 1: extra transition at bit midpoint; Bit == 0: hold steady */
        au_u32 mid_edge = (bits80[b] != 0u) ? 1u : 0u;
        if (mid_edge) {
            mod->polarity = (au_i16)(-mod->polarity);
        }
        au_i16 lv1 = (au_i16)(mod->polarity * AUD_LTC_AMPLITUDE);

        mod->acc_num += hb_num;
        au_u32 n1 = mod->acc_num / hb_den;
        mod->acc_num %= hb_den;

        for (au_u32 s = 0u; s < n1 && pos < out_cap; ++s) {
            out_mono[pos++] = (mid_edge && s == 0u) ? 0 : lv1;
        }
    }
    mod->frames_gen++;
    return pos;
}

/* =========================================================================
 * 5. Detached Privacy-Redacted LTC_NNNN.JSON Sync Sidecar Formatter
 * ========================================================================= */

static au_u32 aud_app_ch(char *dst, au_u32 pos, au_u32 cap, char c) {
    if (pos + 1u < cap) {
        dst[pos++] = c;
        dst[pos] = '\0';
    }
    return pos;
}

static au_u32 aud_app_str(char *dst, au_u32 pos, au_u32 cap, const char *s) {
    if (!s) return pos;
    while (*s && pos + 1u < cap) {
        dst[pos++] = *s++;
    }
    if (cap > 0u) dst[pos] = '\0';
    return pos;
}

static au_u32 aud_app_u32(char *dst, au_u32 pos, au_u32 cap, au_u32 v) {
    char rev[12];
    au_u32 n = 0u;
    if (v == 0u) return aud_app_ch(dst, pos, cap, '0');
    while (v > 0u && n < 10u) {
        rev[n++] = (char)('0' + (v % 10u));
        v /= 10u;
    }
    while (n > 0u) pos = aud_app_ch(dst, pos, cap, rev[--n]);
    return pos;
}

static au_u32 aud_app_u2(char *dst, au_u32 pos, au_u32 cap, au_u32 v) {
    v %= 100u;
    pos = aud_app_ch(dst, pos, cap, (char)('0' + (v / 10u)));
    pos = aud_app_ch(dst, pos, cap, (char)('0' + (v % 10u)));
    return pos;
}

static au_u32 aud_app_tc(char *dst, au_u32 pos, au_u32 cap, const aud_smpte_tc_t *tc) {
    char sep = (tc->drop_frame && tc->fps_mode == (au_u32)AUD_FPS_2997) ? ';' : ':';
    pos = aud_app_u2(dst, pos, cap, tc->hh);
    pos = aud_app_ch(dst, pos, cap, ':');
    pos = aud_app_u2(dst, pos, cap, tc->mm);
    pos = aud_app_ch(dst, pos, cap, ':');
    pos = aud_app_u2(dst, pos, cap, tc->ss);
    pos = aud_app_ch(dst, pos, cap, sep);
    pos = aud_app_u2(dst, pos, cap, tc->ff);
    return pos;
}

au_u32 aud_format_ltc_json(
    char *out_buf, au_u32 out_cap,
    const char *wav_name,
    const aud_smpte_tc_t *start_tc,
    const aud_smpte_tc_t *end_tc,
    au_u32 frame_count,
    au_u32 total_samples)
{
    if (!out_buf || out_cap < 64u || !start_tc || !end_tc) return 0u;
    const char *fps_str = (start_tc->fps_mode == (au_u32)AUD_FPS_25) ? "25"
                        : (start_tc->fps_mode == (au_u32)AUD_FPS_2997) ? "29.97"
                        : "23.976";
    au_u32 dur_ms = (au_u32)(((au_u64)total_samples * 1000ULL + 24000ULL) / (au_u64)AUD_SAMPLE_RATE);

    au_u32 p = 0u;
    out_buf[0] = '\0';
    p = aud_app_str(out_buf, p, out_cap, "{\n  \"schema\": \"a7cii.ltc.v1\",\n");
    p = aud_app_str(out_buf, p, out_cap, "  \"standard\": \"SMPTE ST 12-1\",\n");
    p = aud_app_str(out_buf, p, out_cap, "  \"camera\": \"ILCE-7CM2\",\n");
    p = aud_app_str(out_buf, p, out_cap, "  \"firmware\": \"2.01\",\n");
    p = aud_app_str(out_buf, p, out_cap, "  \"wav\": \"");
    p = aud_app_str(out_buf, p, out_cap, wav_name ? wav_name : "LTC_0001.WAV");
    p = aud_app_str(out_buf, p, out_cap, "\",\n  \"fps\": \"");
    p = aud_app_str(out_buf, p, out_cap, fps_str);
    p = aud_app_str(out_buf, p, out_cap, "\",\n  \"drop_frame\": ");
    p = aud_app_str(out_buf, p, out_cap, start_tc->drop_frame ? "true" : "false");
    p = aud_app_str(out_buf, p, out_cap, ",\n  \"sample_rate\": 48000,\n");
    p = aud_app_str(out_buf, p, out_cap, "  \"channels\": 1,\n");
    p = aud_app_str(out_buf, p, out_cap, "  \"bits_per_sample\": 16,\n");
    p = aud_app_str(out_buf, p, out_cap, "  \"sync_word\": \"0xBFFC\",\n");
    p = aud_app_str(out_buf, p, out_cap, "  \"start_tc\": \"");
    p = aud_app_tc(out_buf, p, out_cap, start_tc);
    p = aud_app_str(out_buf, p, out_cap, "\",\n  \"end_tc\": \"");
    p = aud_app_tc(out_buf, p, out_cap, end_tc);
    p = aud_app_str(out_buf, p, out_cap, "\",\n  \"frames\": ");
    p = aud_app_u32(out_buf, p, out_cap, frame_count);
    p = aud_app_str(out_buf, p, out_cap, ",\n  \"samples\": ");
    p = aud_app_u32(out_buf, p, out_cap, total_samples);
    p = aud_app_str(out_buf, p, out_cap, ",\n  \"duration_ms\": ");
    p = aud_app_u32(out_buf, p, out_cap, dur_ms);
    p = aud_app_str(out_buf, p, out_cap, "\n}\n");
    return p;
}

/* =========================================================================
 * 6. Porter-Duff UNDER (`dst_hud OVER src_audio`) Broadcast OSD Renderer
 * ========================================================================= */

au_u16 aud_composite_under_hud_rgba4444(au_u16 dst_hud, au_u16 src_px) {
    au_u32 sa = (au_u32)(src_px & 0xFu);
    if (sa == 0u) return dst_hud;
    au_u32 da = (au_u32)(dst_hud & 0xFu);
    if (da == 0u) return src_px;
    if (da == 0xFu) return dst_hud;

    au_u32 inv_da = 15u - da;
    au_u32 w_dst  = da * 15u;
    au_u32 w_src  = sa * inv_da;
    au_u32 denom  = w_dst + w_src;
    au_u32 out_a  = (denom + 7u) / 15u;
    if (out_a > 15u) out_a = 15u;
    if (out_a == 0u) return 0u;
    au_u32 half = denom >> 1u;

    au_u32 dr = (au_u32)((dst_hud >> 12u) & 0xFu);
    au_u32 dg = (au_u32)((dst_hud >>  8u) & 0xFu);
    au_u32 db = (au_u32)((dst_hud >>  4u) & 0xFu);
    au_u32 sr = (au_u32)((src_px  >> 12u) & 0xFu);
    au_u32 sg = (au_u32)((src_px  >>  8u) & 0xFu);
    au_u32 sb = (au_u32)((src_px  >>  4u) & 0xFu);

    au_u32 or4 = (dr * w_dst + sr * w_src + half) / denom;
    au_u32 og4 = (dg * w_dst + sg * w_src + half) / denom;
    au_u32 ob4 = (db * w_dst + sb * w_src + half) / denom;
    if (or4 > 15u) or4 = 15u;
    if (og4 > 15u) og4 = 15u;
    if (ob4 > 15u) ob4 = 15u;
    return aud_pack_rgba4444(or4, og4, ob4, out_a);
}

au_u32 aud_composite_under_hud_abgr8888_from_rgba4444(au_u32 dst_hud, au_u16 src_px) {
    au_u32 sa4 = (au_u32)(src_px & 0xFu);
    if (sa4 == 0u) return dst_hud;
    au_u32 sr = ((au_u32)(src_px >> 12u) & 0xFu) * 17u;
    au_u32 sg = ((au_u32)(src_px >>  8u) & 0xFu) * 17u;
    au_u32 sb = ((au_u32)(src_px >>  4u) & 0xFu) * 17u;
    au_u32 sa = sa4 * 17u;

    au_u32 da = (dst_hud >> 24u) & 0xFFu;
    if (da == 0u) return (sa << 24u) | (sb << 16u) | (sg << 8u) | sr;
    if (da == 0xFFu) return dst_hud;

    au_u32 inv_da = 255u - da;
    au_u32 w_dst  = da * 255u;
    au_u32 w_src  = sa * inv_da;
    au_u32 denom  = w_dst + w_src;
    au_u32 half   = denom >> 1u;

    au_u32 dr = (dst_hud >>  0u) & 0xFFu;
    au_u32 dg = (dst_hud >>  8u) & 0xFFu;
    au_u32 db = (dst_hud >> 16u) & 0xFFu;

    au_u32 or8 = (dr * w_dst + sr * w_src + half) / denom;
    au_u32 og8 = (dg * w_dst + sg * w_src + half) / denom;
    au_u32 ob8 = (db * w_dst + sb * w_src + half) / denom;
    au_u32 oa8 = (denom + 127u) / 255u;
    if (or8 > 255u) or8 = 255u;
    if (og8 > 255u) og8 = 255u;
    if (ob8 > 255u) ob8 = 255u;
    if (oa8 > 255u) oa8 = 255u;
    return (oa8 << 24u) | (ob8 << 16u) | (og8 << 8u) | or8;
}

static inline au_u32 aud_glyph_idx(char ch) {
    au_u8 c = (au_u8)ch;
    if (c >= (au_u8)'0' && c <= (au_u8)'9') return 1u + (au_u32)(c - (au_u8)'0');
    if (c >= (au_u8)'A' && c <= (au_u8)'Z') return 11u + (au_u32)(c - (au_u8)'A');
    if (c >= (au_u8)'a' && c <= (au_u8)'z') return 11u + (au_u32)(c - (au_u8)'a');
    if (c == (au_u8)'.') return 37u;
    if (c == (au_u8)':') return 38u;
    if (c == (au_u8)'/') return 39u;
    if (c == (au_u8)'-') return 40u;
    if (c == (au_u8)'+') return 41u;
    if (c == (au_u8)'*') return 42u;
    if (c == (au_u8)'%') return 43u;
    if (c == (au_u8)'!') return 44u;
    if (c == (au_u8)'|') return 45u;
    return 0u;
}

static inline au_u32 aud_bot_safe_y(au_u32 bmp_h) {
    /* 640x480 LCD: strict y < 432; 1024x768 EVF: strict y < 692 (76 px EVF bottom bar!) */
    return (bmp_h >= 700u) ? (bmp_h - 76u) : AUD_SONY_BOT_BAR_Y;
}

static inline void aud_put_px_under(
    void *dst_virt, au_u32 bmp_w, au_u32 bmp_h, au_u32 rowpx, au_u32 fmt,
    au_u32 x, au_u32 y, au_u16 px16)
{
    /* HARD INVARIANT: 0 px overlap with Sony bottom bar (y >= 432 LCD / >= 692 EVF) or top strip! */
    au_u32 bot_lim = aud_bot_safe_y(bmp_h);
    if (x >= bmp_w || y >= bmp_h || y >= bot_lim || y < AUD_SONY_TOP_SAFE_Y) return;
    if (fmt == 1u) {
        au_u16 *p = (au_u16 *)dst_virt + y * rowpx + x;
        *p = aud_composite_under_hud_rgba4444(*p, px16);
    } else if (fmt == 2u) {
        au_u32 *p = (au_u32 *)dst_virt + y * rowpx + x;
        *p = aud_composite_under_hud_abgr8888_from_rgba4444(*p, px16);
    }
}

/* Scratch-free single-panel 640x480 rasterizer (panels <= 592x70 = 41,440 px):
 * Uses a local RGBA4444 line buffer of width <= 600 px (1,200 B on stack!) so glass,
 * VU bars, PPM ticks, oscilloscope traces, and crisp white text never self-occlude,
 * then flushes each scanline strictly Porter-Duff UNDER opaque Sony HUD pixels! */
static inline void aud_row_fill(au_u16 *row, au_u32 x0, au_u32 x1, au_u16 col) {
    for (au_u32 x = x0; x < x1; ++x) row[x] = col;
}

static void aud_row_draw_text(au_u16 *row, au_u32 row_w, au_u32 text_x, au_u32 gy,
                              const char *s, au_u16 fg) {
    if (gy >= 7u || !s) return;
    au_u32 x = text_x;
    for (au_u32 i = 0u; s[i] != '\0'; ++i) {
        au_u32 gi = aud_glyph_idx(s[i]);
        au_u8 bits = k_aud_font5x7[gi][gy];
        for (au_u32 c = 0u; c < 5u; ++c) {
            if (x + c < row_w && (bits & (0x10u >> c)) != 0u) {
                row[x + c] = fg;
            }
        }
        x += 6u;
    }
}

static void aud_format_db_label(char out[10], char ch_lbl, au_i32 db_x10, au_u32 clip) {
    if (clip) {
        out[0] = ch_lbl; out[1] = ' ';
        out[2] = 'C'; out[3] = 'L'; out[4] = 'I'; out[5] = 'P'; out[6] = '!'; out[7] = '\0';
        return;
    }
    au_i32 db_int = (db_x10 - 5) / 10; /* Round to nearest integer dB (-48..0) */
    if (db_x10 >= -4) db_int = 0;
    if (db_int < -48) db_int = -48;
    au_u32 mag = (db_int < 0) ? (au_u32)(-db_int) : 0u;
    out[0] = ch_lbl; out[1] = ' ';
    out[2] = (mag > 0u) ? '-' : ' ';
    out[3] = (char)('0' + (mag / 10u));
    out[4] = (char)('0' + (mag % 10u));
    out[5] = 'D'; out[6] = 'B'; out[7] = '\0';
}

static void aud_format_phase_val(char out[8], au_i32 corr_q10) {
    au_u32 neg = (corr_q10 < 0) ? 1u : 0u;
    au_u32 mag = neg ? (au_u32)(-corr_q10) : (au_u32)corr_q10;
    if (mag > 1000u) mag = 1000u;
    au_u32 cent = (mag + 5u) / 10u; /* 0..100 -> 0.00..1.00 */
    out[0] = neg ? '-' : ((cent > 0u) ? '+' : ' ');
    out[1] = (char)('0' + (cent / 100u));
    out[2] = '.';
    out[3] = (char)('0' + ((cent / 10u) % 10u));
    out[4] = (char)('0' + (cent % 10u));
    out[5] = '\0';
}

static inline au_u16 aud_vu_seg_color(au_u32 seg_idx) {
    /* 48 segments: 0..47 -> -48..-1 dBFS
     *   0..35 (-48..-13 dB): Emerald Green (0x1D6F)
     *  36..45 (-12.. -3 dB): Warm Amber    (0xFB1F)
     *  46..47 ( -2..  0 dB): Broadcast Red (0xF23F) */
    if (seg_idx >= 46u) return 0xF23Fu;
    if (seg_idx >= 36u) return 0xFB1Fu;
    return 0x1D6Fu;
}

void aud_render_hud_offbmp(
    void *dst_virt, au_u32 bmp_w, au_u32 bmp_h, au_u32 rowpx, au_u32 fmt,
    au_u32 mode, const aud_meter_state_t *meter, const aud_scope_ring_t *scope)
{
    if (!dst_virt || !meter || !meter->valid || bmp_w < 320u || bmp_h < 240u || rowpx < bmp_w) {
        return;
    }
    if (mode != (au_u32)AUD_MODE_VU_PEAK &&
        mode != (au_u32)AUD_MODE_VU_PHASE &&
        mode != (au_u32)AUD_MODE_AUDIO_SCOPE) {
        return;
    }

    const au_u16 col_glass   = 0x111Cu; /* Translucent dark Leica glass (A=12/15) */
    const au_u16 col_border  = 0x567Fu; /* Crisp slate-steel hairline */
    const au_u16 col_track   = 0x222Du; /* Inactive LED track */
    const au_u16 col_white   = 0xFFFFu; /* Crisp white text & PPM cursor */
    const au_u16 col_dim     = 0x99AFu; /* Muted scale ruler labels */
    const au_u16 col_green   = 0x1D6Fu; /* Broadcast emerald green */
    const au_u16 col_amber   = 0xFB1Fu; /* Broadcast warm amber */
    const au_u16 col_red     = 0xF23Fu; /* Broadcast crimson clip/phase alert */
    const au_u16 col_cyan    = 0x3CFFu; /* Scope L-channel electric cyan */
    const au_u16 col_gold    = 0xFD3Fu; /* PPM peak tick highlight */

    au_u32 has_clip  = (meter->clip_latch[0] || meter->clip_latch[1]) ? 1u : 0u;
    au_u32 has_phase = (mode != (au_u32)AUD_MODE_VU_PEAK && meter->phase_alert) ? 1u : 0u;
    au_u16 accent = (has_clip || has_phase) ? col_red
                  : (mode == (au_u32)AUD_MODE_AUDIO_SCOPE ? col_cyan : col_green);

    au_u32 panel_w = 592u;
    if (panel_w > bmp_w - 16u) panel_w = bmp_w - 16u;
    au_u32 panel_h = (mode == (au_u32)AUD_MODE_VU_PEAK) ? 48u : 68u;
    au_u32 px0 = (bmp_w - panel_w) / 2u;
    /* Place strictly above Sony bottom bar (y=432 LCD, y=692 EVF) with 8 px clear margin */
    au_u32 bot_lim = aud_bot_safe_y(bmp_h);
    au_u32 py1 = (bmp_h > bot_lim) ? (bot_lim - 8u) : (bmp_h - 8u);
    if (py1 <= panel_h + AUD_SONY_TOP_SAFE_Y) return;
    au_u32 py0 = py1 - panel_h; /* VU: y=376..423, VU+Phase/Scope: y=356..423 */

    char lbl_l[10], lbl_r[10], ph_str[8];
    aud_format_db_label(lbl_l, 'L', meter->rms_db_x10[0], meter->clip_latch[0]);
    aud_format_db_label(lbl_r, 'R', meter->rms_db_x10[1], meter->clip_latch[1]);
    aud_format_phase_val(ph_str, meter->phase_corr_q10);

    au_u16 line[600];

    for (au_u32 dy = 0u; dy < panel_h; ++dy) {
        for (au_u32 dx = 0u; dx < panel_w; ++dx) {
            if ((dy == 0u || dy == panel_h - 1u) && (dx == 0u || dx == panel_w - 1u)) {
                line[dx] = 0u;
            } else if (dy == 0u || dy == panel_h - 1u || dx == 0u || dx == panel_w - 1u) {
                line[dx] = (has_clip || has_phase) ? col_red : col_border;
            } else if (dx <= 3u) {
                line[dx] = accent;
            } else {
                line[dx] = col_glass;
            }
        }

        if (mode == (au_u32)AUD_MODE_VU_PEAK || mode == (au_u32)AUD_MODE_VU_PHASE) {
            /* Scale header row (dy = 4..10) */
            if (dy >= 4u && dy < 11u) {
                au_u32 gy = dy - 4u;
                aud_row_draw_text(line, panel_w, 10u, gy, "VU", col_white);
                aud_row_draw_text(line, panel_w, 30u, gy, "-48", col_dim);
                aud_row_draw_text(line, panel_w, 126u, gy, "-36", col_dim);
                aud_row_draw_text(line, panel_w, 222u, gy, "-24", col_dim);
                aud_row_draw_text(line, panel_w, 318u, gy, "-12", col_amber);
                aud_row_draw_text(line, panel_w, 366u, gy, "-6", col_amber);
                aud_row_draw_text(line, panel_w, 404u, gy, "0", col_red);
                aud_row_draw_text(line, panel_w, 434u, gy, has_clip ? "CLIP!" : "PPM PEAK",
                                  has_clip ? col_red : col_dim);
                if (meter->safety_dsp_mode == 1u) {
                    aud_row_draw_text(line, panel_w, 522u, gy, "SAFE -12DB", col_cyan);
                } else if (meter->safety_dsp_mode == 2u) {
                    aud_row_draw_text(line, panel_w, 534u, gy, "LIM -3DB", col_gold);
                } else if (meter->safety_dsp_mode == 3u) {
                    aud_row_draw_text(line, panel_w, 534u, gy, "SAFE+LIM", col_cyan);
                }
            }

            /* Dual L/R 48-segment VU bars (L: dy=15..25, R: dy=30..40) */
            for (au_u32 ch = 0u; ch < 2u; ++ch) {
                au_u32 by0 = (ch == 0u) ? 15u : 30u;
                if (dy >= by0 && dy < by0 + 11u) {
                    if (dy >= by0 + 2u && dy < by0 + 9u) {
                        char ch_s[2] = { (ch == 0u) ? 'L' : 'R', '\0' };
                        aud_row_draw_text(line, panel_w, 14u, dy - (by0 + 2u), ch_s, col_white);
                    }
                    /* 48 segments x 8 px (6 px lit + 2 px gap) starting at x=30..413 */
                    au_i32 lit_n = (meter->rms_db_x10[ch] + 485) / 10;
                    if (lit_n < 0) lit_n = 0;
                    if (lit_n > 48) lit_n = 48;
                    au_i32 pk_idx = (meter->peak_hold_db_x10[ch] + 480) / 10;
                    if (pk_idx < 0) pk_idx = 0;
                    if (pk_idx > 47) pk_idx = 47;

                    for (au_u32 seg = 0u; seg < 48u; ++seg) {
                        au_u32 sx0 = 30u + seg * 8u;
                        au_u16 scol = ((au_i32)seg < lit_n) ? aud_vu_seg_color(seg) : col_track;
                        aud_row_fill(line, sx0, sx0 + 6u, scol);
                    }
                    /* Crisp 2 px PPM peak-hold cursor */
                    if (meter->peak_hold_db_x10[ch] > AUD_DB_MIN_X10) {
                        au_u32 pk_x = 30u + (au_u32)pk_idx * 8u + 4u;
                        aud_row_fill(line, pk_x, pk_x + 2u,
                                     (pk_idx >= 46) ? col_red : ((pk_idx >= 36) ? col_gold : col_white));
                    }

                    /* Right-side numeric dB or bright crimson CLIP! badge (x=426..584) */
                    if (meter->clip_latch[ch]) {
                        aud_row_fill(line, 426u, 520u, col_red);
                    }
                    if (dy >= by0 + 2u && dy < by0 + 9u) {
                        aud_row_draw_text(line, panel_w, 434u, dy - (by0 + 2u),
                                          (ch == 0u) ? lbl_l : lbl_r,
                                          meter->clip_latch[ch] ? col_white
                                          : ((meter->rms_db_x10[ch] >= -60) ? col_amber : col_white));
                    }
                }
            }

            /* Mode 2: Stereo Phase Correlation Meter (-1.0 .. 0 .. +1.0) at dy=46..63 */
            if (mode == (au_u32)AUD_MODE_VU_PHASE && dy >= 46u && dy < 63u) {
                if (dy == 46u) {
                    aud_row_fill(line, 10u, panel_w - 10u, 0x334Du);
                }
                if (dy >= 51u && dy < 58u) {
                    aud_row_draw_text(line, panel_w, 10u, dy - 51u, "PH", col_dim);
                    aud_row_draw_text(line, panel_w, 30u, dy - 51u, "-1", col_red);
                    aud_row_draw_text(line, panel_w, 404u, dy - 51u, "+1", col_green);
                }
                /* Correlation bar track x=52..396 (344 px; center 0 at x=224, +/-172 px) */
                if (dy >= 50u && dy < 60u) {
                    aud_row_fill(line, 52u, 396u, col_track);
                    au_i32 c = meter->phase_corr_q10;
                    if (c < -1000) c = -1000;
                    if (c >  1000) c =  1000;
                    au_u32 mid_x = 224u;
                    au_u16 pcol = (c >= AUD_PHASE_GREEN_MIN) ? col_green
                                : (c < AUD_PHASE_ALERT_MAX ? col_red : col_amber);
                    if (c > 0) {
                        au_u32 len = (au_u32)((c * 172 + 500) / 1000);
                        aud_row_fill(line, mid_x, mid_x + len, pcol);
                    } else if (c < 0) {
                        au_u32 len = (au_u32)(((-c) * 172 + 500) / 1000);
                        aud_row_fill(line, mid_x - len, mid_x, pcol);
                    }
                    /* Center 0-correlation white tick */
                    aud_row_fill(line, mid_x - 1u, mid_x + 1u, col_white);
                }
                /* Numeric correlation + PHASE! alert pill (x=426..584) */
                if (meter->phase_alert && dy >= 49u && dy < 61u) {
                    aud_row_fill(line, 426u, 584u, col_red);
                }
                if (dy >= 51u && dy < 58u) {
                    aud_row_draw_text(line, panel_w, 434u, dy - 51u, ph_str,
                                      meter->phase_alert ? col_white
                                      : ((meter->phase_corr_q10 >= AUD_PHASE_GREEN_MIN) ? col_green : col_amber));
                    if (meter->phase_alert) {
                        aud_row_draw_text(line, panel_w, 480u, dy - 51u, "PHASE!", col_white);
                    } else if (meter->phase_corr_q10 >= AUD_PHASE_GREEN_MIN) {
                        aud_row_draw_text(line, panel_w, 480u, dy - 51u, "IN-PH", col_green);
                    } else {
                        aud_row_draw_text(line, panel_w, 480u, dy - 51u, "WIDE", col_amber);
                    }
                }
            }
        } else {
            /* Mode 3: Live Scrolling Dual-Channel Audio Envelope Oscilloscope (dy=0..67) */
            /* Scope viewport: x=26..345 (160 cols x 2 px = 320 px), L: dy=6..32, R: dy=36..62 */
            if (dy >= 6u && dy < 62u) {
                if (dy >= 16u && dy < 23u) {
                    aud_row_draw_text(line, panel_w, 12u, dy - 16u, "L", col_cyan);
                } else if (dy >= 46u && dy < 53u) {
                    aud_row_draw_text(line, panel_w, 12u, dy - 46u, "R", col_green);
                }

                if ((dy >= 6u && dy < 32u) || (dy >= 36u && dy < 62u)) {
                    au_u32 ch = (dy < 34u) ? 0u : 1u;
                    au_u32 cy = (ch == 0u) ? 19u : 49u; /* Center 0-axis of 26 px lane */
                    aud_row_fill(line, 26u, 346u, 0x112Du);
                    if (dy == cy) {
                        aud_row_fill(line, 26u, 346u, 0x334Du); /* Center 0-axis hairline */
                    } else if (dy == cy - 6u || dy == cy + 6u) {
                        for (au_u32 gx = 26u; gx < 346u; gx += 8u) line[gx] = 0x223Du;
                    }

                    if (scope) {
                        au_u16 trace_col = (ch == 0u) ? col_cyan : col_green;
                        for (au_u32 c = 0u; c < AUD_SCOPE_COLS; ++c) {
                            au_u32 idx = (scope->head + c) % AUD_SCOPE_COLS;
                            au_i32 v_max = (au_i32)scope->env_max[ch][idx];
                            au_i32 v_min = (au_i32)scope->env_min[ch][idx];
                            /* Map [-127..+127] -> [-12..+12] px around cy */
                            au_i32 y_top = (au_i32)cy - ((v_max * 12) / 127);
                            au_i32 y_bot = (au_i32)cy - ((v_min * 12) / 127);
                            if (y_top > y_bot) { au_i32 t = y_top; y_top = y_bot; y_bot = t; }
                            if ((au_i32)dy >= y_top && (au_i32)dy <= y_bot) {
                                au_u16 px_c = (v_max >= 120 || v_min <= -120) ? col_red : trace_col;
                                au_u32 sx = 26u + c * 2u;
                                line[sx]      = px_c;
                                line[sx + 1u] = px_c;
                            }
                        }
                    }
                }
            }

            /* Right readout panel (x=362..584) */
            if (dy >= 8u && dy < 15u) {
                aud_row_draw_text(line, panel_w, 364u, dy - 8u, "AUDIO SCOPE", col_cyan);
                if (meter->safety_dsp_mode == 1u) {
                    aud_row_draw_text(line, panel_w, 522u, dy - 8u, "SAFE -12DB", col_cyan);
                } else if (meter->safety_dsp_mode == 2u) {
                    aud_row_draw_text(line, panel_w, 534u, dy - 8u, "LIM -3DB", col_gold);
                } else if (meter->safety_dsp_mode == 3u) {
                    aud_row_draw_text(line, panel_w, 534u, dy - 8u, "SAFE+LIM", col_cyan);
                }
            } else if (dy >= 22u && dy < 29u) {
                if (meter->clip_latch[0]) aud_row_fill(line, 360u, 456u, col_red);
                aud_row_draw_text(line, panel_w, 364u, dy - 22u, lbl_l, col_white);
            } else if (dy >= 36u && dy < 43u) {
                if (meter->clip_latch[1]) aud_row_fill(line, 360u, 456u, col_red);
                aud_row_draw_text(line, panel_w, 364u, dy - 36u, lbl_r, col_white);
            } else if (dy >= 50u && dy < 57u) {
                if (meter->phase_alert) aud_row_fill(line, 360u, 578u, col_red);
                aud_row_draw_text(line, panel_w, 364u, dy - 50u, "PH ", col_dim);
                aud_row_draw_text(line, panel_w, 382u, dy - 50u, ph_str,
                                  meter->phase_alert ? col_white : col_green);
                if (meter->phase_alert) {
                    aud_row_draw_text(line, panel_w, 424u, dy - 50u, "PHASE!", col_white);
                }
            }
        }

        au_u32 y = py0 + dy;
        for (au_u32 dx = 0u; dx < panel_w; ++dx) {
            if (line[dx] != 0u) {
                aud_put_px_under(dst_virt, bmp_w, bmp_h, rowpx, fmt, px0 + dx, y, line[dx]);
            }
        }
    }
}
