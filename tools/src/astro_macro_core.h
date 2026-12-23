/*
 * astro_macro_core.h — Pure 64-Bit Fixed-Point Core for Astro & Macro Lab (`astro_macro_lab_c2_v1`)
 * Target: Sony ILCE-7CM2 (a7C II, Firmware Ver. 2.01) & Host/QEMU AArch64 Unit Tests
 *
 * Strictly freestanding: 0 float, 0 libm, 0 libc, 0 dynamic alloc, 0 NVRAM, 0 ADRP, 0 LSE.
 *
 * Engines:
 *   1. Native CP Hardware >30s Bulb Intervalometer State Machine (thermal gap doubling >= 45C)
 *   2. Optical Macro DoF A->B Focus Stack Calculator & Execution State Machine (FF/APS-C, 70%/50%)
 *   3. Sub-Pixel Star HFR / FWHM Focus-Peak Engine + 32-Sample Rolling V-Curve Ring Buffer
 *   4. 650 nm Pure Crimson (G==0 && B==0) Night-Vision OffBitmap HUD Renderer (RGBA4444 + ABGR8888)
 */
#ifndef ASTRO_MACRO_CORE_H
#define ASTRO_MACRO_CORE_H

#ifndef ASTRO_TYPES_DEFINED
#define ASTRO_TYPES_DEFINED
typedef unsigned char      u8;
typedef unsigned short     u16;
typedef unsigned int       u32;
typedef int                i32;
#ifndef HOST_TEST
typedef unsigned long      u64;
typedef long               i64;
#else
typedef unsigned long long u64;
typedef long long          i64;
#endif
#endif

/* =========================================================================
 * Menu Row Indices (8 Exclusive Rows 362..369 on Leaf 0x05AE7018, didx=0x0057, grp=87)
 * ========================================================================= */
#define ASTRO_ROW_ABORT        0u /* 362: Off / Abort Run */
#define ASTRO_ROW_BULB_60      1u /* 363: Bulb 60s x 25 (5s cooling gap) */
#define ASTRO_ROW_BULB_120     2u /* 364: Bulb 120s x 25 (10s cooling gap) */
#define ASTRO_ROW_BULB_300     3u /* 365: Bulb 300s x 10 (15s cooling gap) */
#define ASTRO_ROW_STACK_SET_A  4u /* 366: Stack: Set Near A */
#define ASTRO_ROW_STACK_SET_B  5u /* 367: Stack: Set Far B (re-tap toggles 70%/50% Ultra) */
#define ASTRO_ROW_STACK_RUN    6u /* 368: Run Stack (DoF) */
#define ASTRO_ROW_STAR_HFR     7u /* 369: Star HFR Meter */
#define ASTRO_NROWS            8u

/* Active Engine Modes */
#define ASTRO_MODE_IDLE        0u
#define ASTRO_MODE_BULB        1u
#define ASTRO_MODE_STACK       2u
#define ASTRO_MODE_HFR         3u

/* Circle of Confusion (micrometers) & Optical Bounds */
#define ASTRO_COC_FF_UM        29u         /* 0.029 mm Full-Frame CoC */
#define ASTRO_COC_APSC_UM      19u         /* 0.019 mm APS-C / S35 CoC */
#define ASTRO_DIST_INF_MM      0x7FFFFFFFu
#define ASTRO_DIST_MAX_FINITE  200000u     /* 200 m finite optical clamp (prevents u64 overflow) */
#define ASTRO_STACK_MIN_SHOTS  2u
#define ASTRO_STACK_MAX_SHOTS  99u

/* Bulb Intervalometer Thermal Threshold */
#define ASTRO_THERMAL_WARN_C   45          /* >= 45C doubles cooling gap for dark-current control */
#define ASTRO_WAIT_IDLE_MAX_MS 15000u      /* Safety timeout waiting for STILL_LOCK/still_status IDLE */

/* Star HFR ROI & Thresholds */
#define ASTRO_ROI_W            128u
#define ASTRO_ROI_H            128u
#define ASTRO_HFR_MARGIN       15u         /* Keeps r in [10..14] outer sky annulus strictly inside ROI */
#define ASTRO_STAR_MIN_Y       120u        /* Minimum valid peak luma */
#define ASTRO_STAR_MAX_Y       240u        /* Maximum unsaturated peak luma */
#define ASTRO_STAR_SAT_Y       250u        /* Clipped/saturated core rejection threshold */
#define ASTRO_VCURVE_CAP       32u

/* Sony Shutter Type & Focus Mode Enums (Verified Ver. 2.01 appFw.so) */
#define ASTRO_SHUT_AUTO        0u
#define ASTRO_SHUT_MECH        1u
#define ASTRO_SHUT_ELEC        2u          /* Silent Electronic Shutter via PID 0x40CE */
#define ASTRO_FMODE_MF         6u          /* Volatile Manual Focus via PID 0x4023 */

/* Error / Abort Codes */
#define ASTRO_ERR_OK           0u
#define ASTRO_ERR_NOT_STILLS   1u
#define ASTRO_ERR_REC_ACTIVE   2u
#define ASTRO_ERR_NOT_BULB     3u
#define ASTRO_ERR_USER_ABORT   4u
#define ASTRO_ERR_SHUTDOWN     5u
#define ASTRO_ERR_NO_MARKS     6u
#define ASTRO_ERR_NO_LENS      7u
#define ASTRO_ERR_LENS_SWAP    8u
#define ASTRO_ERR_IPC_FAIL     9u
#define ASTRO_ERR_TIMEOUT      10u
#define ASTRO_ERR_SAME_MARKS   11u

/* =========================================================================
 * Pure 64-Bit Integer Math Utilities (0 float, 0 libm)
 * ========================================================================= */

/* Bit-exact floor(sqrt(x)) for 64-bit unsigned integer (0 float, 0 division!) */
static inline u64 astro_isqrt64(u64 x) {
    u64 op  = x;
    u64 res = 0ULL;
    u64 one = 1ULL << 62u;
    while (one > op) {
        one >>= 2u;
    }
    while (one != 0ULL) {
        if (op >= res + one) {
            op  -= res + one;
            res  = (res >> 1u) + one;
        } else {
            res >>= 1u;
        }
        one >>= 2u;
    }
    return res;
}

static inline u32 astro_abs_diff_u32(u32 a, u32 b) {
    return (a >= b) ? (a - b) : (b - a);
}

static inline u32 astro_normalize_focal_mm(u32 raw_f) {
    u32 mm = (raw_f > 5000u) ? (raw_f / 100u) : ((raw_f >= 200u) ? ((raw_f + 5u) / 10u) : raw_f);
    if (mm < 4u || mm > 2000u) return 0u;
    return mm;
}

static inline u16 astro_normalize_aperture_x10(u32 raw_a) {
    u32 ax10 = (raw_a >= 100u) ? ((raw_a + 5u) / 10u) : raw_a;
    if (ax10 < 7u || ax10 > 640u) return 0u;
    return (u16)ax10;
}

/* =========================================================================
 * Freestanding String Formatting Helpers
 * ========================================================================= */
static inline u32 astro_append_ch(char *dst, u32 pos, u32 cap, char c) {
    if (pos + 1u < cap) {
        dst[pos++] = c;
        dst[pos]   = '\0';
    }
    return pos;
}

static inline u32 astro_append_str(char *dst, u32 pos, u32 cap, const char *s) {
    if (!s) return pos;
    while (*s && pos + 1u < cap) {
        dst[pos++] = *s++;
    }
    if (cap > 0u) dst[pos] = '\0';
    return pos;
}

static inline u32 astro_append_u32(char *dst, u32 pos, u32 cap, u32 v) {
    char tmp[12];
    u32 n = 0u;
    if (v == 0u) return astro_append_ch(dst, pos, cap, '0');
    while (v > 0u && n < 10u) {
        tmp[n++] = (char)('0' + (v % 10u));
        v /= 10u;
    }
    while (n > 0u) pos = astro_append_ch(dst, pos, cap, tmp[--n]);
    return pos;
}

static inline u32 astro_append_u2(char *dst, u32 pos, u32 cap, u32 v) {
    if (v > 99u) v %= 100u;
    pos = astro_append_ch(dst, pos, cap, (char)('0' + (v / 10u)));
    pos = astro_append_ch(dst, pos, cap, (char)('0' + (v % 10u)));
    return pos;
}

static inline u32 astro_append_u3(char *dst, u32 pos, u32 cap, u32 v) {
    if (v > 999u) v = 999u;
    pos = astro_append_ch(dst, pos, cap, (char)('0' + (v / 100u)));
    pos = astro_append_ch(dst, pos, cap, (char)('0' + ((v / 10u) % 10u)));
    pos = astro_append_ch(dst, pos, cap, (char)('0' + (v % 10u)));
    return pos;
}

/* Format distance in mm as "0.30M", "1.45M", "INF", or "ENC" */
static inline u32 astro_append_dist_m(char *dst, u32 pos, u32 cap, u32 dist_mm) {
    if (dist_mm == ASTRO_DIST_INF_MM) {
        return astro_append_str(dst, pos, cap, "INF");
    }
    if (dist_mm == 0u) {
        return astro_append_str(dst, pos, cap, "ENC");
    }
    u32 cm = (dist_mm + 5u) / 10u; /* rounded centimeters */
    u32 m  = cm / 100u;
    u32 c  = cm % 100u;
    pos = astro_append_u32(dst, pos, cap, m);
    pos = astro_append_ch(dst, pos, cap, '.');
    pos = astro_append_u2(dst, pos, cap, c);
    pos = astro_append_ch(dst, pos, cap, 'M');
    return pos;
}

/* Format Q8 fixed-point value as "X.XX" (e.g. 466 -> "1.82") */
static inline u32 astro_append_q8_x100(char *dst, u32 pos, u32 cap, u32 q8) {
    u32 x100 = (q8 * 100u + 128u) >> 8u;
    pos = astro_append_u32(dst, pos, cap, x100 / 100u);
    pos = astro_append_ch(dst, pos, cap, '.');
    pos = astro_append_u2(dst, pos, cap, x100 % 100u);
    return pos;
}

/* =========================================================================
 * 1. Native CP Hardware >30s Bulb Intervalometer State Machine
 * ========================================================================= */
#define ASTRO_BULB_ST_IDLE       0u
#define ASTRO_BULB_ST_ARM        1u
#define ASTRO_BULB_ST_EXPOSING   2u
#define ASTRO_BULB_ST_WAIT_IDLE  3u
#define ASTRO_BULB_ST_COOLING    4u
#define ASTRO_BULB_ST_DONE       5u
#define ASTRO_BULB_ST_ABORTED    6u

#define ASTRO_BCMD_NONE          0u
#define ASTRO_BCMD_ARM_AND_START 1u /* PID 0x4159(mode=0, sec=exp_sec) + PID 0x4038(trig=0) */
#define ASTRO_BCMD_CAPTURE_END   2u /* PID 0x4039(trig=0) */
#define ASTRO_BCMD_DISARM        3u /* PID 0x4159(mode=1, sec=0) */
#define ASTRO_BCMD_ABORT_CLEAN   4u /* PID 0x4039(trig=0) [if exposing] + PID 0x4159(mode=1, sec=0) */

struct astro_bulb_preset {
    u32 exp_sec;
    u32 total_frames;
    u32 base_gap_sec;
};

static inline struct astro_bulb_preset astro_bulb_preset_for_row(u32 row) {
    struct astro_bulb_preset p = { 60u, 25u, 5u };
    if (row == ASTRO_ROW_BULB_120) {
        p.exp_sec = 120u; p.total_frames = 25u; p.base_gap_sec = 10u;
    } else if (row == ASTRO_ROW_BULB_300) {
        p.exp_sec = 300u; p.total_frames = 10u; p.base_gap_sec = 15u;
    }
    return p;
}

struct astro_bulb_sm {
    u32 state;            /* ASTRO_BULB_ST_* */
    u32 exp_sec;          /* 60, 120, or 300 */
    u32 total_frames;     /* 25 or 10 */
    u32 base_gap_sec;     /* 5, 10, or 15 */
    u32 eff_gap_sec;      /* base_gap_sec or 2 * base_gap_sec when cmos_temp >= 45C */
    u32 frames_done;      /* 0..total_frames */
    u32 cur_frame;        /* 1-based active frame index */
    u32 phase_elapsed_ms; /* elapsed ms in EXPOSING / WAIT_IDLE / COOLING */
    u32 bulb_armed;       /* 1 if PID 0x4159(mode=0) is currently armed in CP */
    u32 exposing_hw;      /* 1 if PID 0x4038 was sent and PID 0x4039 not yet sent */
    u32 thermal_extended; /* 1 if current cooling gap was doubled due to cmos_temp >= 45C */
    u32 thermal_ext_cnt;  /* total thermal gap extensions in this run */
    i32 last_cmos_c;      /* latest CMOS temperature sample */
    u32 abort_reason;     /* ASTRO_ERR_* */
};

struct astro_bulb_obs {
    u32 sysmode;          /* 2 = Stills */
    u32 rec_status;       /* 0 = Standby */
    u32 bulb_state;       /* != 0 when exposure dial is set to BULB */
    u32 still_status;     /* 0 = IDLE */
    u32 still_lock;       /* 0 = unlocked/ready */
    i32 cmos_temp_c;      /* sensor temp in deg C */
    u32 cancel_req;       /* 1 = user abort (Row 0) */
    u32 shutdown_req;     /* 1 = L38 Put-Back */
};

struct astro_bulb_cmd {
    u32 kind;             /* ASTRO_BCMD_* */
    u32 exp_sec;          /* duration for ASTRO_BCMD_ARM_AND_START */
    u32 send_cap_end;     /* 1 on ABORT_CLEAN if capture was open */
};

static inline void astro_zero_bytes(void *dst, u32 n) {
    volatile u8 *p = (volatile u8 *)dst;
    for (u32 i = 0u; i < n; i++) p[i] = 0u;
}

static inline void astro_copy_bytes(void *dst, const void *src, u32 n) {
    volatile u8 *d = (volatile u8 *)dst;
    const u8 *s = (const u8 *)src;
    for (u32 i = 0u; i < n; i++) d[i] = s[i];
}

static inline void astro_bulb_init(struct astro_bulb_sm *b, u32 exp_sec,
                                   u32 total_frames, u32 base_gap_sec) {
    astro_zero_bytes(b, (u32)sizeof(*b));
    b->exp_sec      = (exp_sec >= 1u && exp_sec <= 3600u) ? exp_sec : 60u;
    b->total_frames = (total_frames >= 1u && total_frames <= 999u) ? total_frames : 1u;
    b->base_gap_sec = (base_gap_sec >= 1u && base_gap_sec <= 300u) ? base_gap_sec : 5u;
    b->eff_gap_sec  = b->base_gap_sec;
    b->state        = ASTRO_BULB_ST_ARM;
    b->cur_frame    = 1u;
}

static inline u32 astro_bulb_step(struct astro_bulb_sm *b, const struct astro_bulb_obs *obs,
                                  u32 dt_ms, struct astro_bulb_cmd *out) {
    out->kind         = ASTRO_BCMD_NONE;
    out->exp_sec      = 0u;
    out->send_cap_end = 0u;
    if (!b || !obs) return ASTRO_BULB_ST_IDLE;
    if (b->state == ASTRO_BULB_ST_IDLE || b->state == ASTRO_BULB_ST_DONE ||
        b->state == ASTRO_BULB_ST_ABORTED) {
        return b->state;
    }

    b->last_cmos_c = obs->cmos_temp_c;

    /* Universal safety abort checks on every tick */
    u32 abort_err = ASTRO_ERR_OK;
    if (obs->shutdown_req) {
        abort_err = ASTRO_ERR_SHUTDOWN;
    } else if (obs->cancel_req) {
        abort_err = ASTRO_ERR_USER_ABORT;
    } else if (obs->sysmode != 2u) {
        abort_err = ASTRO_ERR_NOT_STILLS;
    } else if (obs->rec_status != 0u) {
        abort_err = ASTRO_ERR_REC_ACTIVE;
    } else if (obs->bulb_state == 0u) {
        abort_err = ASTRO_ERR_NOT_BULB;
    }

    if (abort_err != ASTRO_ERR_OK) {
        b->abort_reason = abort_err;
        if (b->bulb_armed || b->exposing_hw) {
            out->kind         = ASTRO_BCMD_ABORT_CLEAN;
            out->send_cap_end = b->exposing_hw;
        }
        b->bulb_armed  = 0u;
        b->exposing_hw = 0u;
        b->state       = ASTRO_BULB_ST_ABORTED;
        return b->state;
    }

    if (b->state == ASTRO_BULB_ST_ARM) {
        /* Wait until camera is idle before launching frame */
        if (obs->still_lock != 0u || obs->still_status != 0u) {
            b->phase_elapsed_ms += dt_ms;
            if (b->phase_elapsed_ms >= ASTRO_WAIT_IDLE_MAX_MS) {
                b->abort_reason = ASTRO_ERR_TIMEOUT;
                if (b->bulb_armed) out->kind = ASTRO_BCMD_DISARM;
                b->bulb_armed = 0u;
                b->state      = ASTRO_BULB_ST_ABORTED;
            }
            return b->state;
        }
        b->cur_frame        = b->frames_done + 1u;
        b->phase_elapsed_ms = 0u;
        b->bulb_armed       = 1u;
        b->exposing_hw      = 1u;
        b->state            = ASTRO_BULB_ST_EXPOSING;
        out->kind           = ASTRO_BCMD_ARM_AND_START;
        out->exp_sec        = b->exp_sec;
        return b->state;
    }

    if (b->state == ASTRO_BULB_ST_EXPOSING) {
        b->phase_elapsed_ms += dt_ms;
        u64 target_ms = (u64)b->exp_sec * 1000ULL;
        if ((u64)b->phase_elapsed_ms >= target_ms) {
            b->phase_elapsed_ms = 0u;
            b->exposing_hw      = 0u;
            b->state            = ASTRO_BULB_ST_WAIT_IDLE;
            out->kind           = ASTRO_BCMD_CAPTURE_END;
        }
        return b->state;
    }

    if (b->state == ASTRO_BULB_ST_WAIT_IDLE) {
        if (obs->still_lock == 0u && obs->still_status == 0u) {
            b->frames_done++;
            b->phase_elapsed_ms = 0u;
            if (b->frames_done >= b->total_frames) {
                b->bulb_armed = 0u;
                b->state      = ASTRO_BULB_ST_DONE;
                out->kind     = ASTRO_BCMD_DISARM;
                return b->state;
            }
            /* Thermal dark-current guard: CMOS >= 45C automatically doubles cooling gap! */
            if (obs->cmos_temp_c >= ASTRO_THERMAL_WARN_C && obs->cmos_temp_c < 120) {
                b->eff_gap_sec      = b->base_gap_sec * 2u;
                b->thermal_extended = 1u;
                b->thermal_ext_cnt++;
            } else {
                b->eff_gap_sec      = b->base_gap_sec;
                b->thermal_extended = 0u;
            }
            b->state = ASTRO_BULB_ST_COOLING;
            return b->state;
        }
        b->phase_elapsed_ms += dt_ms;
        if (b->phase_elapsed_ms >= ASTRO_WAIT_IDLE_MAX_MS) {
            b->abort_reason = ASTRO_ERR_TIMEOUT;
            b->bulb_armed   = 0u;
            b->state        = ASTRO_BULB_ST_ABORTED;
            out->kind       = ASTRO_BCMD_DISARM;
        }
        return b->state;
    }

    if (b->state == ASTRO_BULB_ST_COOLING) {
        b->phase_elapsed_ms += dt_ms;
        u64 gap_ms = (u64)b->eff_gap_sec * 1000ULL;
        if ((u64)b->phase_elapsed_ms >= gap_ms) {
            b->phase_elapsed_ms = 0u;
            b->state            = ASTRO_BULB_ST_ARM;
        }
        return b->state;
    }

    return b->state;
}

/* =========================================================================
 * 2. Automated Optical-DoF A->B Focus Stacker Math & State Machine
 * ========================================================================= */
#define ASTRO_STACK_MODE_NONE      0u
#define ASTRO_STACK_MODE_OPTICAL   1u /* Encoded lens: optical CoC/DoF progression + diopter mapping */
#define ASTRO_STACK_MODE_UNENCODED 2u /* Unencoded lens: uniform motor encoder stepping */

/* Pure 64-bit integer Optical Macro Depth of Field in micrometers (0 float, 0 div-by-zero!):
 *   m = f / max(1, d - f)
 *   DoF(d) = 2 * N * c * (1 + m) / m^2
 *          = (aperture_x10 * c_um * u * (u + f)) / (5 * f^2)   [in micrometers]
 * where u = max(1, d - f) in mm. */
static inline u64 astro_calc_dof_um(u32 focal_mm, u16 aperture_x10, u32 apsc, u32 dist_mm) {
    if (focal_mm < 4u || focal_mm > 2000u) return 0ULL;
    if (aperture_x10 < 7u || aperture_x10 > 640u) return 0ULL;
    if (dist_mm == 0u || dist_mm == ASTRO_DIST_INF_MM) return 0ULL;
    if (dist_mm > ASTRO_DIST_MAX_FINITE) dist_mm = ASTRO_DIST_MAX_FINITE;

    u64 f    = (u64)focal_mm;
    u64 d    = (u64)dist_mm;
    u64 u    = (d > f) ? (d - f) : 1ULL; /* max(1, d - f) in mm */
    u64 c_um = apsc ? (u64)ASTRO_COC_APSC_UM : (u64)ASTRO_COC_FF_UM;
    u64 num  = (u64)aperture_x10 * c_um * u * (u + f);
    u64 den  = 5ULL * f * f;
    if (den == 0ULL) return 0ULL;
    u64 dof_um = (num + (den >> 1u)) / den;
    return (dof_um > 0ULL) ? dof_um : 1ULL;
}

/* Compute diopter-space Q16 interpolation weight t in [0..65536] for distance d_um
 * between near_um and far_um (linear in 1/d = thin-lens motor displacement!). */
static inline u32 astro_diopter_lerp_q16(u64 near_um, u64 far_um, u64 d_um) {
    if (far_um <= near_um) return 0u;
    if (d_um <= near_um)   return 0u;
    if (d_um >= far_um)    return 65536u;
    /* t = ((d - near) * far) / ((far - near) * d) in Q16.
     * Scale micrometers -> 0.1 mm (divide by 100) to keep u64 product well below 2^64. */
    u64 n = (near_um + 50ULL) / 100ULL;
    u64 f = (far_um  + 50ULL) / 100ULL;
    u64 x = (d_um    + 50ULL) / 100ULL;
    if (n == 0ULL) n = 1ULL;
    if (x == 0ULL) x = 1ULL;
    if (f <= n) return 0u;
    u64 num = (x - n) * f;
    u64 den = (f - n) * x;
    if (den == 0ULL) return 65536u;
    u64 q16 = ((num << 16u) + (den >> 1u)) / den;
    return (q16 > 65536ULL) ? 65536u : (u32)q16;
}

static inline u32 astro_lerp_pos_q16(u32 pos_a, u32 pos_b, u32 t_q16) {
    if (t_q16 >= 65536u) return pos_b;
    if (t_q16 == 0u)     return pos_a;
    if (pos_b >= pos_a) {
        u64 span = (u64)(pos_b - pos_a);
        return pos_a + (u32)((span * (u64)t_q16 + 32768ULL) >> 16u);
    } else {
        u64 span = (u64)(pos_a - pos_b);
        return pos_a - (u32)((span * (u64)t_q16 + 32768ULL) >> 16u);
    }
}

struct astro_stack_plan {
    u32 mode;                              /* ASTRO_STACK_MODE_* */
    u32 shot_count;                        /* 2..99 */
    u32 alpha_pct;                         /* 70 or 50 */
    u32 clamped_cap;                       /* 1 if optical count exceeded 99 and was capped */
    u32 dof_start_um;                      /* DoF at dist_a (micrometers, 0 if unencoded) */
    u32 target_dist_mm[ASTRO_STACK_MAX_SHOTS];
    u32 target_pos[ASTRO_STACK_MAX_SHOTS];
};

/* Plan an A->B optical-DoF (or unencoded encoder-step) focus stack.
 * Guarantees shot_count in [2..99], monotonic targets from pos_a -> pos_b, 0 float, 0 div-by-zero. */
static inline int astro_plan_focus_stack(u32 pos_a, u32 pos_b,
                                         u32 dist_a_mm, u32 dist_b_mm,
                                         u32 focal_mm, u16 aperture_x10, u32 apsc,
                                         u32 alpha_pct, struct astro_stack_plan *plan) {
    if (!plan) return 0;
    astro_zero_bytes(plan, (u32)sizeof(*plan));
    if (alpha_pct < 20u || alpha_pct > 100u) alpha_pct = 70u;
    plan->alpha_pct = alpha_pct;

    u32 enc_span = astro_abs_diff_u32(pos_a, pos_b);
    int opt_valid = (focal_mm >= 4u && focal_mm <= 2000u &&
                     aperture_x10 >= 7u && aperture_x10 <= 640u &&
                     dist_a_mm > 0u && dist_a_mm < ASTRO_DIST_INF_MM &&
                     dist_b_mm > 0u && dist_b_mm < ASTRO_DIST_INF_MM &&
                     dist_a_mm != dist_b_mm);

    if (!opt_valid) {
        /* Unencoded / manual-distance fallback: uniform motor encoder stepping between pos_a and pos_b */
        if (enc_span == 0u) return 0;
        plan->mode = ASTRO_STACK_MODE_UNENCODED;
        u32 enc_step = (alpha_pct <= 55u) ? 24u : 36u;
        u32 n = (enc_span + enc_step - 1u) / enc_step + 1u;
        if (n < ASTRO_STACK_MIN_SHOTS) n = ASTRO_STACK_MIN_SHOTS;
        if (n > ASTRO_STACK_MAX_SHOTS) {
            n = ASTRO_STACK_MAX_SHOTS;
            plan->clamped_cap = 1u;
        }
        plan->shot_count = n;
        for (u32 i = 0u; i < n; i++) {
            u32 t_q16 = (i == n - 1u) ? 65536u : (u32)(((u64)i << 16u) / (u64)(n - 1u));
            plan->target_pos[i]     = astro_lerp_pos_q16(pos_a, pos_b, t_q16);
            plan->target_dist_mm[i] = 0u;
        }
        return 1;
    }

    plan->mode = ASTRO_STACK_MODE_OPTICAL;
    u32 da = (dist_a_mm > ASTRO_DIST_MAX_FINITE) ? ASTRO_DIST_MAX_FINITE : dist_a_mm;
    u32 db = (dist_b_mm > ASTRO_DIST_MAX_FINITE) ? ASTRO_DIST_MAX_FINITE : dist_b_mm;
    int forward = (db > da) ? 1 : 0;
    u32 near_mm = forward ? da : db;
    u32 far_mm  = forward ? db : da;
    u64 near_um = (u64)near_mm * 1000ULL;
    u64 far_um  = (u64)far_mm  * 1000ULL;

    u64 dof_a = astro_calc_dof_um(focal_mm, aperture_x10, apsc, da);
    plan->dof_start_um = (dof_a > 0xFFFFFFFFULL) ? 0xFFFFFFFFu : (u32)dof_a;

    /* Walk optical DoF progression from near_um -> far_um in micrometer precision */
    u64 pts_um[ASTRO_STACK_MAX_SHOTS];
    u32 count = 0u;
    u64 cur_um = near_um;
    pts_um[count++] = cur_um;

    while (cur_um < far_um && count < ASTRO_STACK_MAX_SHOTS) {
        u32 cur_mm = (u32)((cur_um + 500ULL) / 1000ULL);
        if (cur_mm < 1u) cur_mm = 1u;
        u64 dof_um = astro_calc_dof_um(focal_mm, aperture_x10, apsc, cur_mm);
        u64 step_um = (dof_um * (u64)alpha_pct + 50ULL) / 100ULL;
        if (step_um < 25ULL) step_um = 25ULL; /* 25 um minimum optical increment */
        u64 nxt = cur_um + step_um;
        if (nxt >= far_um) {
            pts_um[count++] = far_um;
            cur_um = far_um;
            break;
        }
        pts_um[count++] = nxt;
        cur_um = nxt;
    }

    if (cur_um < far_um) {
        /* Optical step count exceeded 99 -> cap cleanly at 99 shots evenly in diopter space! */
        plan->clamped_cap = 1u;
        count = ASTRO_STACK_MAX_SHOTS;
        /* Distribute 99 shots linearly in diopter space between near_mm and far_mm */
        for (u32 i = 0u; i < count; i++) {
            u32 t_q16 = (i == count - 1u) ? 65536u : (u32)(((u64)i << 16u) / (u64)(count - 1u));
            /* Interpolate distance d(t) = 1 / ((1-t)/near + t/far) = (near*far) / (far - t*(far-near)) */
            u64 span = far_um - near_um;
            u64 den  = far_um - ((span * (u64)t_q16 + 32768ULL) >> 16u);
            if (den == 0ULL) den = 1ULL;
            /* Scale by 100 to prevent overflow */
            u64 n10 = (near_um + 50ULL) / 100ULL;
            u64 f10 = (far_um  + 50ULL) / 100ULL;
            u64 d10 = (den     + 50ULL) / 100ULL;
            if (d10 == 0ULL) d10 = 1ULL;
            u64 d_um = ((n10 * f10) / d10) * 100ULL;
            if (i == 0u) d_um = near_um;
            if (i == count - 1u) d_um = far_um;
            pts_um[i] = d_um;
        }
    }

    if (count < ASTRO_STACK_MIN_SHOTS) {
        pts_um[0] = near_um;
        pts_um[1] = far_um;
        count = ASTRO_STACK_MIN_SHOTS;
    }

    plan->shot_count = count;
    for (u32 i = 0u; i < count; i++) {
        u64 d_um = forward ? pts_um[i] : pts_um[count - 1u - i];
        u32 t_near_far = astro_diopter_lerp_q16(near_um, far_um, d_um);
        u32 t_ab = forward ? t_near_far : (65536u - t_near_far);
        plan->target_dist_mm[i] = (u32)((d_um + 500ULL) / 1000ULL);
        plan->target_pos[i]     = astro_lerp_pos_q16(pos_a, pos_b, t_ab);
    }
    plan->target_pos[0]         = pos_a;
    plan->target_pos[count - 1] = pos_b;
    return 1;
}

/* Focus Stacker Execution State Machine */
#define ASTRO_STACK_ST_IDLE       0u
#define ASTRO_STACK_ST_SETUP      1u
#define ASTRO_STACK_ST_MOVE       2u
#define ASTRO_STACK_ST_SETTLE     3u
#define ASTRO_STACK_ST_FIRE       4u
#define ASTRO_STACK_ST_WAIT_SHOT  5u
#define ASTRO_STACK_ST_RESTORE    6u
#define ASTRO_STACK_ST_DONE       7u
#define ASTRO_STACK_ST_ABORTED    8u

#define ASTRO_SCMD_NONE           0u
#define ASTRO_SCMD_ENGAGE_MODES   1u /* Save & set Silent E-Shutter (PID 0x40CE=2) + Volatile MF (PID 0x4023=6) */
#define ASTRO_SCMD_FOCUS_DIRECT   2u /* PID 0x4175(cmd=0, target_pos, speed=4) */
#define ASTRO_SCMD_FOCUS_STEP     3u /* PID 0x4020(dir, step) fine trim if needed */
#define ASTRO_SCMD_SHUTTER_PULSE  4u /* PID 0x4038(trig=0) + PID 0x4039(trig=0) */
#define ASTRO_SCMD_RESTORE_MODES  5u /* PID 0x4175(cmd=6) stop + restore Shutter Type & AF Mode */

#define ASTRO_STACK_SETTLE_MS     150u  /* Mechanical vibration damping before shutter release */
#define ASTRO_STACK_MOVE_MAX_MS   2500u /* Per-step focus settle timeout */
#define ASTRO_STACK_POS_TOL       8u    /* Focus encoder settle tolerance */

struct astro_stack_sm {
    u32 state;
    u32 shot_idx;          /* 0..shot_count-1 */
    u32 shot_count;
    u32 shots_taken;
    u32 expected_lens_id;
    u32 orig_shutter_type;
    u32 orig_focus_mode;
    u32 modes_engaged;     /* 1 once Silent E-Shutter + MF were applied (MUST restore!) */
    u32 move_issued;
    u32 phase_elapsed_ms;
    u32 abort_reason;
    struct astro_stack_plan plan;
};

struct astro_stack_obs {
    u32 sysmode;
    u32 rec_status;
    u32 still_status;
    u32 still_lock;
    u32 cur_pos;
    u32 cur_lens_id;
    u32 pos_read_ok;
    u32 cur_shutter_type;
    u32 cur_focus_mode;
    u32 cancel_req;
    u32 shutdown_req;
};

struct astro_stack_cmd {
    u32 kind;
    u32 target_pos;
    i32 step_dir;
    u32 step_amt;
    u32 restore_shutter;
    u32 restore_fmode;
};

static inline void astro_stack_init(struct astro_stack_sm *st,
                                    const struct astro_stack_plan *plan,
                                    u32 lens_id) {
    astro_zero_bytes(st, (u32)sizeof(*st));
    if (!plan || plan->shot_count < ASTRO_STACK_MIN_SHOTS ||
        plan->shot_count > ASTRO_STACK_MAX_SHOTS) {
        st->state        = ASTRO_STACK_ST_ABORTED;
        st->abort_reason = ASTRO_ERR_NO_MARKS;
        return;
    }
    astro_copy_bytes(&st->plan, plan, (u32)sizeof(st->plan));
    st->shot_count       = plan->shot_count;
    st->expected_lens_id = lens_id;
    st->state            = ASTRO_STACK_ST_SETUP;
}

static inline u32 astro_stack_step(struct astro_stack_sm *st,
                                   const struct astro_stack_obs *obs,
                                   u32 dt_ms, struct astro_stack_cmd *out) {
    out->kind            = ASTRO_SCMD_NONE;
    out->target_pos      = 0u;
    out->step_dir        = 0;
    out->step_amt        = 0u;
    out->restore_shutter = st->orig_shutter_type;
    out->restore_fmode   = st->orig_focus_mode;
    if (!st || !obs) return ASTRO_STACK_ST_IDLE;
    if (st->state == ASTRO_STACK_ST_IDLE || st->state == ASTRO_STACK_ST_DONE ||
        st->state == ASTRO_STACK_ST_ABORTED) {
        return st->state;
    }

    /* Safety abort guards */
    u32 abort_err = ASTRO_ERR_OK;
    if (obs->shutdown_req) {
        abort_err = ASTRO_ERR_SHUTDOWN;
    } else if (obs->cancel_req) {
        abort_err = ASTRO_ERR_USER_ABORT;
    } else if (obs->sysmode != 2u) {
        abort_err = ASTRO_ERR_NOT_STILLS;
    } else if (obs->rec_status != 0u) {
        abort_err = ASTRO_ERR_REC_ACTIVE;
    } else if (st->expected_lens_id != 0u && obs->pos_read_ok &&
               obs->cur_lens_id != st->expected_lens_id) {
        abort_err = ASTRO_ERR_LENS_SWAP;
    }

    if (abort_err != ASTRO_ERR_OK) {
        st->abort_reason = abort_err;
        if (st->modes_engaged) {
            out->kind            = ASTRO_SCMD_RESTORE_MODES;
            out->restore_shutter = st->orig_shutter_type;
            out->restore_fmode   = st->orig_focus_mode;
            st->modes_engaged    = 0u;
        }
        st->state = ASTRO_STACK_ST_ABORTED;
        return st->state;
    }

    if (st->state == ASTRO_STACK_ST_SETUP) {
        st->orig_shutter_type = (obs->cur_shutter_type <= 2u) ? obs->cur_shutter_type : ASTRO_SHUT_AUTO;
        st->orig_focus_mode   = obs->cur_focus_mode;
        st->modes_engaged     = 1u;
        st->shot_idx          = 0u;
        st->move_issued       = 0u;
        st->phase_elapsed_ms  = 0u;
        st->state             = ASTRO_STACK_ST_MOVE;
        out->kind             = ASTRO_SCMD_ENGAGE_MODES;
        return st->state;
    }

    if (st->state == ASTRO_STACK_ST_MOVE) {
        u32 tgt = st->plan.target_pos[st->shot_idx];
        if (!st->move_issued) {
            st->move_issued      = 1u;
            st->phase_elapsed_ms = 0u;
            if (obs->pos_read_ok && astro_abs_diff_u32(obs->cur_pos, tgt) <= ASTRO_STACK_POS_TOL) {
                st->state = ASTRO_STACK_ST_SETTLE;
                return st->state;
            }
            out->kind       = ASTRO_SCMD_FOCUS_DIRECT;
            out->target_pos = tgt;
            return st->state;
        }
        st->phase_elapsed_ms += dt_ms;
        if (obs->pos_read_ok && astro_abs_diff_u32(obs->cur_pos, tgt) <= ASTRO_STACK_POS_TOL) {
            st->phase_elapsed_ms = 0u;
            st->state            = ASTRO_STACK_ST_SETTLE;
            return st->state;
        }
        if (st->phase_elapsed_ms >= ASTRO_STACK_MOVE_MAX_MS) {
            /* Graceful settle progression even on slow/unencoded motor feedback */
            st->phase_elapsed_ms = 0u;
            st->state            = ASTRO_STACK_ST_SETTLE;
            return st->state;
        }
        /* Optional fine MF step nudge after 400 ms if native preset didn't reach tolerance */
        if (obs->pos_read_ok && st->phase_elapsed_ms >= 400u && (st->phase_elapsed_ms % 100u) < dt_ms) {
            u32 diff = astro_abs_diff_u32(obs->cur_pos, tgt);
            u32 step = (diff > 32u) ? 16u : ((diff > 8u) ? (diff >> 1u) : 1u);
            out->kind     = ASTRO_SCMD_FOCUS_STEP;
            out->step_dir = (tgt > obs->cur_pos) ? 1 : -1;
            out->step_amt = step;
        }
        return st->state;
    }

    if (st->state == ASTRO_STACK_ST_SETTLE) {
        st->phase_elapsed_ms += dt_ms;
        if (st->phase_elapsed_ms >= ASTRO_STACK_SETTLE_MS) {
            st->phase_elapsed_ms = 0u;
            st->state            = ASTRO_STACK_ST_FIRE;
        }
        return st->state;
    }

    if (st->state == ASTRO_STACK_ST_FIRE) {
        /* Mandatory STILL_LOCK / still_status interlock BEFORE firing shutter! */
        if (obs->still_lock != 0u || obs->still_status != 0u) {
            st->phase_elapsed_ms += dt_ms;
            if (st->phase_elapsed_ms >= ASTRO_WAIT_IDLE_MAX_MS) {
                st->abort_reason = ASTRO_ERR_TIMEOUT;
                out->kind            = ASTRO_SCMD_RESTORE_MODES;
                out->restore_shutter = st->orig_shutter_type;
                out->restore_fmode   = st->orig_focus_mode;
                st->modes_engaged    = 0u;
                st->state            = ASTRO_STACK_ST_ABORTED;
            }
            return st->state;
        }
        st->phase_elapsed_ms = 0u;
        st->state            = ASTRO_STACK_ST_WAIT_SHOT;
        out->kind            = ASTRO_SCMD_SHUTTER_PULSE;
        return st->state;
    }

    if (st->state == ASTRO_STACK_ST_WAIT_SHOT) {
        st->phase_elapsed_ms += dt_ms;
        /* Wait at least one tick + STILL_LOCK & still_status IDLE confirmation */
        if (st->phase_elapsed_ms >= dt_ms && obs->still_lock == 0u && obs->still_status == 0u) {
            st->shots_taken++;
            st->shot_idx++;
            st->move_issued      = 0u;
            st->phase_elapsed_ms = 0u;
            if (st->shot_idx >= st->shot_count) {
                st->state = ASTRO_STACK_ST_RESTORE;
            } else {
                st->state = ASTRO_STACK_ST_MOVE;
            }
            return st->state;
        }
        if (st->phase_elapsed_ms >= ASTRO_WAIT_IDLE_MAX_MS) {
            st->abort_reason     = ASTRO_ERR_TIMEOUT;
            out->kind            = ASTRO_SCMD_RESTORE_MODES;
            out->restore_shutter = st->orig_shutter_type;
            out->restore_fmode   = st->orig_focus_mode;
            st->modes_engaged    = 0u;
            st->state            = ASTRO_STACK_ST_ABORTED;
        }
        return st->state;
    }

    if (st->state == ASTRO_STACK_ST_RESTORE) {
        if (st->modes_engaged) {
            out->kind            = ASTRO_SCMD_RESTORE_MODES;
            out->restore_shutter = st->orig_shutter_type;
            out->restore_fmode   = st->orig_focus_mode;
            st->modes_engaged    = 0u;
        }
        st->state = ASTRO_STACK_ST_DONE;
        return st->state;
    }

    return st->state;
}

/* =========================================================================
 * 3. Sub-Pixel Star HFR / FWHM Engine + 32-Sample Rolling V-Curve
 * ========================================================================= */
struct astro_hfr_result {
    u32 found;        /* 1 = valid unsaturated star measured, 0 = none */
    u32 peak_x;       /* integer peak X */
    u32 peak_y;       /* integer peak Y */
    u32 peak_val;     /* luma at peak (120..240) */
    u32 bg_median;    /* outer annulus [10..14] median sky background B */
    u32 xc_q8;        /* flux-weighted sub-pixel centroid X (Q8) */
    u32 yc_q8;        /* flux-weighted sub-pixel centroid Y (Q8) */
    u32 hfr_q8;       /* Half-Flux Radius in Q8 (256 = 1.00 px) */
    u32 fwhm_q8;      /* FWHM = 2 * HFR in Q8 */
    u32 sat_rejected; /* count of clipped/saturated (Y >= 250) star cores rejected */
    u64 total_flux;   /* background-subtracted star flux */
};

struct astro_vcurve {
    u16 samples[ASTRO_VCURVE_CAP]; /* rolling hfr_q8 history */
    u32 head;                      /* next write index [0..31] */
    u32 count;                     /* valid samples [0..32] */
    u16 min_hfr_q8;                /* lowest (sharpest) HFR observed in session */
    u16 last_hfr_q8;               /* most recent HFR */
    u32 at_best;                   /* 1 if last_hfr_q8 is within ~6% of min_hfr_q8 */
};

static inline void astro_vcurve_reset(struct astro_vcurve *vc) {
    if (!vc) return;
    astro_zero_bytes(vc, (u32)sizeof(*vc));
}

static inline void astro_vcurve_push(struct astro_vcurve *vc, u32 hfr_q8) {
    if (!vc || hfr_q8 == 0u) return;
    u16 v = (hfr_q8 > 0xFFFFu) ? 0xFFFFu : (u16)hfr_q8;
    vc->samples[vc->head] = v;
    vc->head = (vc->head + 1u) & (ASTRO_VCURVE_CAP - 1u);
    if (vc->count < ASTRO_VCURVE_CAP) vc->count++;
    vc->last_hfr_q8 = v;
    if (vc->min_hfr_q8 == 0u || v < vc->min_hfr_q8) {
        vc->min_hfr_q8 = v;
    }
    u32 tol = (u32)vc->min_hfr_q8 + ((u32)vc->min_hfr_q8 >> 4u) + 8u;
    vc->at_best = ((u32)v <= tol) ? 1u : 0u;
}

/* Pure integer sub-pixel Star HFR / FWHM measurement over an 8-bit luma ROI (128x128 or 160x160):
 *   1. Scans interior for brightest non-saturated local max (120 <= Y <= 240), strictly rejecting
 *      any candidate within a 5x5 neighborhood of a clipped/saturated pixel (Y >= 250).
 *   2. Computes exact median sky background B from outer annulus r in [10..14] via O(256) histogram.
 *   3. Computes flux-weighted centroid (xc_q8, yc_q8) in Q8 over inner aperture r <= 9.
 *   4. Computes exact Half-Flux Radius (hfr_q8) via integer isqrt64 and FWHM_q8 = 2 * hfr_q8. */
static inline int astro_calc_star_hfr(const u8 *roi_y, u32 w, u32 h, u32 stride,
                                      struct astro_hfr_result *out) {
    if (!out) return 0;
    astro_zero_bytes(out, (u32)sizeof(*out));
    if (!roi_y || w < 36u || h < 36u || stride < w) return 0;

    u32 best_x = 0u, best_y = 0u, best_val = 0u, best_sum3 = 0u;
    u32 sat_rej = 0u;

    /* Pass 1: Locate brightest non-saturated star peak (120 <= Y <= 240, rejecting Y >= 250 cores!) */
    for (u32 y = ASTRO_HFR_MARGIN; y + ASTRO_HFR_MARGIN < h; y++) {
        const u8 *row = roi_y + y * stride;
        for (u32 x = ASTRO_HFR_MARGIN; x + ASTRO_HFR_MARGIN < w; x++) {
            u32 v = row[x];
            if (v >= ASTRO_STAR_SAT_Y) {
                /* Count saturated local maxima for diagnostics */
                if (v >= roi_y[(y - 1u) * stride + x] && v >= roi_y[(y + 1u) * stride + x] &&
                    v >= row[x - 1u] && v >= row[x + 1u]) {
                    sat_rej++;
                }
                continue;
            }
            if (v < ASTRO_STAR_MIN_Y || v > ASTRO_STAR_MAX_Y) continue;

            /* Fast 4-neighbor reject before full 5x5 neighborhood check */
            if (v < row[x - 1u] || v < row[x + 1u] ||
                v < roi_y[(y - 1u) * stride + x] || v < roi_y[(y + 1u) * stride + x]) {
                continue;
            }

            /* 5x5 local max + saturated-halo rejection (no Y >= 250 within r <= 4!) */
            int is_max = 1;
            int near_sat = 0;
            u32 sum3 = 0u;
            for (i32 dy = -4; dy <= 4; dy++) {
                const u8 *nr = roi_y + (u32)((i32)y + dy) * stride;
                for (i32 dx = -4; dx <= 4; dx++) {
                    u32 nv = nr[(u32)((i32)x + dx)];
                    if (nv >= ASTRO_STAR_SAT_Y) {
                        near_sat = 1;
                        break;
                    }
                    if (dy >= -2 && dy <= 2 && dx >= -2 && dx <= 2) {
                        if (nv > v) {
                            is_max = 0;
                        }
                    }
                    if (dy >= -1 && dy <= 1 && dx >= -1 && dx <= 1) {
                        sum3 += nv;
                    }
                }
                if (near_sat) break;
            }
            if (near_sat || !is_max) continue;

            if (v > best_val || (v == best_val && sum3 > best_sum3)) {
                best_val  = v;
                best_sum3 = sum3;
                best_x    = x;
                best_y    = y;
            }
        }
    }

    out->sat_rejected = sat_rej;
    if (best_val == 0u) return 0;

    /* Pass 2: Exact median sky background B from outer annulus r in [10..14] (100 <= r^2 <= 196) */
    u16 hist[256];
    for (u32 i = 0u; i < 256u; i++) hist[i] = 0u;
    u32 ann_cnt = 0u;
    for (i32 dy = -14; dy <= 14; dy++) {
        const u8 *row = roi_y + (u32)((i32)best_y + dy) * stride;
        for (i32 dx = -14; dx <= 14; dx++) {
            u32 r2 = (u32)(dx * dx + dy * dy);
            if (r2 >= 100u && r2 <= 196u) {
                u32 pv = row[(u32)((i32)best_x + dx)];
                hist[pv]++;
                ann_cnt++;
            }
        }
    }
    u32 bg = 0u;
    u32 half = (ann_cnt + 1u) >> 1u;
    u32 acc = 0u;
    for (u32 i = 0u; i < 256u; i++) {
        acc += (u32)hist[i];
        if (acc >= half) {
            bg = i;
            break;
        }
    }
    if (best_val <= bg + 16u) return 0; /* Insufficient SNR above sky background */

    /* Pass 3: Flux-weighted sub-pixel centroid (xc_q8, yc_q8) over inner aperture r <= 9 (r^2 <= 81) */
    u64 sum_f  = 0ULL;
    u64 sum_fx = 0ULL;
    u64 sum_fy = 0ULL;
    for (i32 dy = -9; dy <= 9; dy++) {
        u32 py = (u32)((i32)best_y + dy);
        const u8 *row = roi_y + py * stride;
        for (i32 dx = -9; dx <= 9; dx++) {
            if ((u32)(dx * dx + dy * dy) > 81u) continue;
            u32 px = (u32)((i32)best_x + dx);
            u32 pv = row[px];
            if (pv > bg) {
                u64 fl = (u64)(pv - bg);
                sum_f  += fl;
                sum_fx += fl * ((u64)px << 8u);
                sum_fy += fl * ((u64)py << 8u);
            }
        }
    }
    if (sum_f == 0ULL) return 0;

    u32 xc_q8 = (u32)((sum_fx + (sum_f >> 1u)) / sum_f);
    u32 yc_q8 = (u32)((sum_fy + (sum_f >> 1u)) / sum_f);

    /* Pass 4: Exact Half-Flux Radius (hfr_q8) via integer isqrt64 over inner aperture r <= 9 */
    u64 sum_fr = 0ULL;
    for (i32 dy = -9; dy <= 9; dy++) {
        u32 py = (u32)((i32)best_y + dy);
        const u8 *row = roi_y + py * stride;
        for (i32 dx = -9; dx <= 9; dx++) {
            if ((u32)(dx * dx + dy * dy) > 81u) continue;
            u32 px = (u32)((i32)best_x + dx);
            u32 pv = row[px];
            if (pv > bg) {
                u64 fl = (u64)(pv - bg);
                i64 dqx = (i64)((u64)px << 8u) - (i64)xc_q8;
                i64 dqy = (i64)((u64)py << 8u) - (i64)yc_q8;
                u64 r2_q16 = (u64)(dqx * dqx) + (u64)(dqy * dqy);
                u64 r_q8   = astro_isqrt64(r2_q16);
                sum_fr += fl * r_q8;
            }
        }
    }

    u32 hfr_q8 = (u32)((sum_fr + (sum_f >> 1u)) / sum_f);
    out->found      = 1u;
    out->peak_x     = best_x;
    out->peak_y     = best_y;
    out->peak_val   = best_val;
    out->bg_median  = bg;
    out->xc_q8      = xc_q8;
    out->yc_q8      = yc_q8;
    out->hfr_q8     = hfr_q8;
    out->fwhm_q8    = hfr_q8 * 2u;
    out->total_flux = sum_f;
    return 1;
}

/* =========================================================================
 * 4. 650 nm Pure Crimson (G==0 && B==0) Night-Vision OffBitmap HUD Renderer
 * ========================================================================= */

/* Snapshot passed to OffBitmap renderer (lock-free copy from volatile data page) */
struct astro_hud_snap {
    u32 active_mode;      /* ASTRO_MODE_BULB / STACK / HFR */
    /* Bulb telemetry */
    u32 bulb_state;       /* ASTRO_BULB_ST_* */
    u32 bulb_frame;       /* 1-based current frame */
    u32 bulb_total;       /* total frames */
    u32 bulb_rem_sec;     /* remaining seconds in current exposure or cooling */
    u32 bulb_prog_pct;    /* 0..100 */
    u32 bulb_thermal_ext; /* 1 if cooling gap doubled (>= 45C) */
    i32 bulb_cmos_c;
    /* Stack telemetry */
    u32 stack_shot;       /* 1-based current shot */
    u32 stack_total;      /* total shots */
    u32 stack_alpha_pct;  /* 70 or 50 */
    u32 dist_a_mm;
    u32 dist_b_mm;
    /* Star HFR telemetry */
    u32 hfr_found;
    u32 hfr_q8;
    u32 fwhm_q8;
    struct astro_vcurve vc;
};

/* Compact 5x7 uppercase + digit + punctuation glyph table (zero inline .text jump tables!) */
static inline void astro_glyph_5x7(char c, u8 rows[7]) {
    if (c >= 'a' && c <= 'z') c = (char)(c - ('a' - 'A'));
    static const char KEYS[40] = "0123456789ABCDEFGHIKLMNOPRSTUVWX./-%!*>";
    static const u8 GLYPHS[39][7] = {
        { 0x0E,0x11,0x13,0x15,0x19,0x11,0x0E }, /* 0 */
        { 0x04,0x0C,0x04,0x04,0x04,0x04,0x0E }, /* 1 */
        { 0x0E,0x11,0x01,0x06,0x08,0x10,0x1F }, /* 2 */
        { 0x1E,0x01,0x01,0x0E,0x01,0x01,0x1E }, /* 3 */
        { 0x02,0x06,0x0A,0x12,0x1F,0x02,0x02 }, /* 4 */
        { 0x1F,0x10,0x1E,0x01,0x01,0x11,0x0E }, /* 5 */
        { 0x06,0x08,0x10,0x1E,0x11,0x11,0x0E }, /* 6 */
        { 0x1F,0x01,0x02,0x04,0x08,0x08,0x08 }, /* 7 */
        { 0x0E,0x11,0x11,0x0E,0x11,0x11,0x0E }, /* 8 */
        { 0x0E,0x11,0x11,0x0F,0x01,0x02,0x0C }, /* 9 */
        { 0x0E,0x11,0x11,0x1F,0x11,0x11,0x11 }, /* A */
        { 0x1E,0x11,0x11,0x1E,0x11,0x11,0x1E }, /* B */
        { 0x0E,0x11,0x10,0x10,0x10,0x11,0x0E }, /* C */
        { 0x1E,0x11,0x11,0x11,0x11,0x11,0x1E }, /* D */
        { 0x1F,0x10,0x10,0x1E,0x10,0x10,0x1F }, /* E */
        { 0x1F,0x10,0x10,0x1E,0x10,0x10,0x10 }, /* F */
        { 0x0E,0x11,0x10,0x17,0x11,0x11,0x0F }, /* G */
        { 0x11,0x11,0x11,0x1F,0x11,0x11,0x11 }, /* H */
        { 0x0E,0x04,0x04,0x04,0x04,0x04,0x0E }, /* I */
        { 0x11,0x12,0x14,0x18,0x14,0x12,0x11 }, /* K */
        { 0x10,0x10,0x10,0x10,0x10,0x10,0x1F }, /* L */
        { 0x11,0x1B,0x15,0x15,0x11,0x11,0x11 }, /* M */
        { 0x11,0x19,0x15,0x13,0x11,0x11,0x11 }, /* N */
        { 0x0E,0x11,0x11,0x11,0x11,0x11,0x0E }, /* O */
        { 0x1E,0x11,0x11,0x1E,0x10,0x10,0x10 }, /* P */
        { 0x1E,0x11,0x11,0x1E,0x14,0x12,0x11 }, /* R */
        { 0x0F,0x10,0x10,0x0E,0x01,0x01,0x1E }, /* S */
        { 0x1F,0x04,0x04,0x04,0x04,0x04,0x04 }, /* T */
        { 0x11,0x11,0x11,0x11,0x11,0x11,0x0E }, /* U */
        { 0x11,0x11,0x11,0x11,0x11,0x0A,0x04 }, /* V */
        { 0x11,0x11,0x11,0x15,0x15,0x1B,0x11 }, /* W */
        { 0x11,0x11,0x0A,0x04,0x0A,0x11,0x11 }, /* X */
        { 0x00,0x00,0x00,0x00,0x00,0x0C,0x0C }, /* . */
        { 0x01,0x02,0x02,0x04,0x08,0x08,0x10 }, /* / */
        { 0x00,0x00,0x00,0x1F,0x00,0x00,0x00 }, /* - */
        { 0x19,0x19,0x02,0x04,0x08,0x13,0x13 }, /* % */
        { 0x04,0x04,0x04,0x04,0x04,0x00,0x04 }, /* ! */
        { 0x00,0x15,0x0E,0x1F,0x0E,0x15,0x00 }, /* * */
        { 0x10,0x08,0x04,0x02,0x04,0x08,0x10 }, /* > */
    };
    for (u32 k = 0u; k < 39u; k++) {
        if (KEYS[k] == c) {
            for (u32 i = 0u; i < 7u; i++) rows[i] = GLYPHS[k][i];
            return;
        }
    }
    for (u32 i = 0u; i < 7u; i++) rows[i] = 0u;
}

static inline void astro_fill_rect(void *dst, u32 bw, u32 bh, u32 rowpx, u32 fmt,
                                   u32 x0, u32 y0, u32 w, u32 h, u16 px4444, u32 px8888) {
    if (x0 >= bw || y0 >= bh || w == 0u || h == 0u) return;
    u32 x1 = x0 + w; if (x1 > bw) x1 = bw;
    u32 y1 = y0 + h; if (y1 > bh) y1 = bh;
    for (u32 y = y0; y < y1; y++) {
        if (fmt == 1u) {
            u16 *row = ((u16 *)dst) + y * rowpx;
            for (u32 x = x0; x < x1; x++) row[x] = px4444;
        } else {
            u32 *row = ((u32 *)dst) + y * rowpx;
            for (u32 x = x0; x < x1; x++) row[x] = px8888;
        }
    }
}

static inline void astro_draw_text(void *dst, u32 bw, u32 bh, u32 rowpx, u32 fmt,
                                   u32 x0, u32 y0, u32 scale, const char *s,
                                   u16 px4444, u32 px8888) {
    if (!s || scale == 0u) return;
    u32 cx = x0;
    for (u32 i = 0u; s[i] != '\0'; i++) {
        u8 g[7];
        astro_glyph_5x7(s[i], g);
        for (u32 ry = 0u; ry < 7u; ry++) {
            u8 bits = g[ry];
            for (u32 rx = 0u; rx < 5u; rx++) {
                if ((bits & (1u << (4u - rx))) != 0u) {
                    astro_fill_rect(dst, bw, bh, rowpx, fmt,
                                    cx + rx * scale, y0 + ry * scale, scale, scale,
                                    px4444, px8888);
                }
            }
        }
        cx += 6u * scale;
        if (cx >= bw) break;
    }
}

/* Render 650 nm Pure Crimson (STRICTLY G==0 && B==0!) Night-Vision HUD Badge + V-Curve Sparkline + Progress Strip.
 *   fmt == 1 (RGBA4444): bits [15:12]=R, [11:8]=G(0), [7:4]=B(0), [3:0]=A -> (px & 0x0FF0u) == 0u!
 *   fmt == 0 (ABGR8888): bits [31:24]=A, [23:16]=B(0), [15:8]=G(0), [7:0]=R -> (px & 0x00FFFF00u) == 0u! */
static inline u32 astro_render_hud_bitmap(void *dst, u32 bw, u32 bh, u32 rowpx, u32 fmt,
                                          const struct astro_hud_snap *s) {
    if (!dst || !s || s->active_mode == ASTRO_MODE_IDLE) return 0u;
    if (bw < 220u || bh < 120u || rowpx < bw) return 0u;

    /* 650 nm Pure Crimson Palette — ZERO Green, ZERO Blue in EVERY color! */
    const u16 R4_BG     = 0x200Eu;  const u32 R8_BG     = 0xE800001Cu;
    const u16 R4_WELL   = 0x100Eu;  const u32 R8_WELL   = 0xF0000010u;
    const u16 R4_BORDER = 0x700Fu;  const u32 R8_BORDER = 0xFF000070u;
    const u16 R4_DIM    = 0xA00Fu;  const u32 R8_DIM    = 0xFF0000A8u;
    const u16 R4_BRIGHT = 0xF00Fu;  const u32 R8_BRIGHT = 0xFF0000F8u;

    u32 sc = (bw >= 720u) ? 2u : 1u;
    u32 pw = (sc == 2u) ? 312u : 196u;
    u32 ph = (sc == 2u) ? 128u : 84u;
    u32 x0 = (bw > pw + 16u) ? (bw - pw - 16u) : 4u;
    u32 y0 = 16u;

    /* Crimson outer border + dark red-black scotopic panel */
    astro_fill_rect(dst, bw, bh, rowpx, fmt, x0, y0, pw, ph, R4_BORDER, R8_BORDER);
    astro_fill_rect(dst, bw, bh, rowpx, fmt, x0 + 2u, y0 + 2u, pw - 4u, ph - 4u, R4_BG, R8_BG);

    u32 tx = x0 + 8u;
    u32 ty = y0 + 7u;
    char line1[40], line2[40];

    if (s->active_mode == ASTRO_MODE_HFR) {
        /* Line 1: HFR & FWHM */
        u32 p = 0u;
        line1[0] = '\0';
        p = astro_append_str(line1, p, sizeof(line1), "HFR ");
        if (s->hfr_found && s->hfr_q8 > 0u) {
            p = astro_append_q8_x100(line1, p, sizeof(line1), s->hfr_q8);
            p = astro_append_str(line1, p, sizeof(line1), " FWHM ");
            p = astro_append_q8_x100(line1, p, sizeof(line1), s->fwhm_q8);
        } else {
            p = astro_append_str(line1, p, sizeof(line1), "--- NO STAR");
        }
        astro_draw_text(dst, bw, bh, rowpx, fmt, tx, ty, sc, line1, R4_BRIGHT, R8_BRIGHT);

        /* Line 2: Best MIN HFR + Focus Peak Lock indicator */
        p = 0u;
        line2[0] = '\0';
        p = astro_append_str(line2, p, sizeof(line2), "MIN ");
        if (s->vc.min_hfr_q8 > 0u) {
            p = astro_append_q8_x100(line2, p, sizeof(line2), s->vc.min_hfr_q8);
            if (s->vc.at_best) p = astro_append_str(line2, p, sizeof(line2), " PEAK!");
        } else {
            p = astro_append_str(line2, p, sizeof(line2), "---");
        }
        u32 ty2 = ty + 7u * sc + 5u;
        astro_draw_text(dst, bw, bh, rowpx, fmt, tx, ty2, sc, line2, R4_DIM, R8_DIM);

        /* 32-Sample Rolling V-Curve Sparkline Plot */
        u32 gx = x0 + 8u;
        u32 gy = ty2 + 7u * sc + 6u;
        u32 gw = pw - 16u;
        u32 gh = (y0 + ph - 8u > gy) ? (y0 + ph - 8u - gy) : 20u;
        astro_fill_rect(dst, bw, bh, rowpx, fmt, gx, gy, gw, gh, R4_WELL, R8_WELL);

        u32 cnt = s->vc.count;
        if (cnt > 0u) {
            u32 lo = 0xFFFFu, hi = 0u;
            for (u32 k = 0u; k < cnt; k++) {
                u32 idx = (s->vc.head + ASTRO_VCURVE_CAP - cnt + k) & (ASTRO_VCURVE_CAP - 1u);
                u32 v   = s->vc.samples[idx];
                if (v < lo) lo = v;
                if (v > hi) hi = v;
            }
            if (hi < lo + 64u) hi = lo + 64u; /* Prevent flat-line div-by-zero */
            u32 span = hi - lo;

            /* Reference baseline for global minimum (sharpest focus) */
            if (s->vc.min_hfr_q8 >= lo && s->vc.min_hfr_q8 <= hi) {
                u32 norm_min = ((u32)(s->vc.min_hfr_q8 - lo) * (gh - 4u)) / span;
                u32 min_y = gy + gh - 2u - norm_min;
                for (u32 rx = gx + 2u; rx + 3u < gx + gw; rx += 6u) {
                    astro_fill_rect(dst, bw, bh, rowpx, fmt, rx, min_y, 3u, 1u, R4_BORDER, R8_BORDER);
                }
            }

            /* Plot each rolling sample as a crisp crimson bar/dot (lower Y = sharper HFR!) */
            u32 col_w = gw / ASTRO_VCURVE_CAP;
            if (col_w < 2u) col_w = 2u;
            for (u32 k = 0u; k < cnt; k++) {
                u32 idx = (s->vc.head + ASTRO_VCURVE_CAP - cnt + k) & (ASTRO_VCURVE_CAP - 1u);
                u32 v   = s->vc.samples[idx];
                u32 norm = ((v - lo) * (gh - 6u)) / span;
                u32 py = gy + gh - 4u - norm;
                u32 px = gx + 2u + k * col_w;
                u16 c4 = (k == cnt - 1u) ? R4_BRIGHT : R4_DIM;
                u32 c8 = (k == cnt - 1u) ? R8_BRIGHT : R8_DIM;
                u32 dot = (k == cnt - 1u) ? (sc + 2u) : (sc + 1u);
                astro_fill_rect(dst, bw, bh, rowpx, fmt, px, py, dot, dot, c4, c8);
            }
        }
        return 1u;
    }

    if (s->active_mode == ASTRO_MODE_BULB) {
        u32 p = 0u;
        line1[0] = '\0';
        p = astro_append_str(line1, p, sizeof(line1),
                             (s->bulb_state == ASTRO_BULB_ST_COOLING) ? "COOL " : "BULB ");
        p = astro_append_u2(line1, p, sizeof(line1), s->bulb_frame);
        p = astro_append_ch(line1, p, sizeof(line1), '/');
        p = astro_append_u2(line1, p, sizeof(line1), s->bulb_total);
        p = astro_append_ch(line1, p, sizeof(line1), ' ');
        p = astro_append_u3(line1, p, sizeof(line1), s->bulb_rem_sec);
        p = astro_append_ch(line1, p, sizeof(line1), 'S');
        astro_draw_text(dst, bw, bh, rowpx, fmt, tx, ty, sc, line1, R4_BRIGHT, R8_BRIGHT);

        p = 0u;
        line2[0] = '\0';
        p = astro_append_str(line2, p, sizeof(line2), "CMOS ");
        if (s->bulb_cmos_c > 0 && s->bulb_cmos_c < 120) {
            p = astro_append_u2(line2, p, sizeof(line2), (u32)s->bulb_cmos_c);
            p = astro_append_ch(line2, p, sizeof(line2), 'C');
        } else {
            p = astro_append_str(line2, p, sizeof(line2), "--C");
        }
        if (s->bulb_thermal_ext) {
            p = astro_append_str(line2, p, sizeof(line2), " GAP*2!");
        }
        u32 ty2 = ty + 7u * sc + 8u;
        astro_draw_text(dst, bw, bh, rowpx, fmt, tx, ty2, sc, line2, R4_DIM, R8_DIM);

        /* Bottom crimson progress strip */
        u32 bx = x0 + 8u;
        u32 bw_bar = pw - 16u;
        u32 bh_bar = (sc == 2u) ? 14u : 10u;
        u32 by = y0 + ph - bh_bar - 10u;
        astro_fill_rect(dst, bw, bh, rowpx, fmt, bx, by, bw_bar, bh_bar, R4_WELL, R8_WELL);
        u32 pct = (s->bulb_prog_pct <= 100u) ? s->bulb_prog_pct : 100u;
        u32 fill_w = (bw_bar * pct) / 100u;
        if (fill_w > 0u) {
            astro_fill_rect(dst, bw, bh, rowpx, fmt, bx, by, fill_w, bh_bar, R4_BRIGHT, R8_BRIGHT);
        }
        return 1u;
    }

    if (s->active_mode == ASTRO_MODE_STACK) {
        u32 p = 0u;
        line1[0] = '\0';
        p = astro_append_str(line1, p, sizeof(line1), "STACK ");
        p = astro_append_u2(line1, p, sizeof(line1), s->stack_shot);
        p = astro_append_ch(line1, p, sizeof(line1), '/');
        p = astro_append_u2(line1, p, sizeof(line1), s->stack_total);
        p = astro_append_ch(line1, p, sizeof(line1), ' ');
        p = astro_append_u2(line1, p, sizeof(line1), s->stack_alpha_pct);
        p = astro_append_ch(line1, p, sizeof(line1), '%');
        astro_draw_text(dst, bw, bh, rowpx, fmt, tx, ty, sc, line1, R4_BRIGHT, R8_BRIGHT);

        p = 0u;
        line2[0] = '\0';
        p = astro_append_dist_m(line2, p, sizeof(line2), s->dist_a_mm);
        p = astro_append_str(line2, p, sizeof(line2), " -> ");
        p = astro_append_dist_m(line2, p, sizeof(line2), s->dist_b_mm);
        u32 ty2 = ty + 7u * sc + 8u;
        astro_draw_text(dst, bw, bh, rowpx, fmt, tx, ty2, sc, line2, R4_DIM, R8_DIM);

        u32 bx = x0 + 8u;
        u32 bw_bar = pw - 16u;
        u32 bh_bar = (sc == 2u) ? 14u : 10u;
        u32 by = y0 + ph - bh_bar - 10u;
        astro_fill_rect(dst, bw, bh, rowpx, fmt, bx, by, bw_bar, bh_bar, R4_WELL, R8_WELL);
        u32 fill_w = (s->stack_total > 0u) ? ((bw_bar * s->stack_shot) / s->stack_total) : 0u;
        if (fill_w > bw_bar) fill_w = bw_bar;
        if (fill_w > 0u) {
            astro_fill_rect(dst, bw, bh, rowpx, fmt, bx, by, fill_w, bh_bar, R4_BRIGHT, R8_BRIGHT);
        }
        return 1u;
    }

    return 0u;
}

#endif /* ASTRO_MACRO_CORE_H */
