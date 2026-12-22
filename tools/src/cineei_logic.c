/*
 * cineei_logic.c — Pure C reference model & verifier for Sony ILCE-7CM2 (a7C II Ver. 2.01)
 * Dual-CPU Cine EI / Cine EI Quick (Base ISO 800 / 3200) stop-offset & menu-range logic.
 *
 * Mirrors Sony appFw.so verbatim:
 *   - 0x48b3038 : EI enum (0..25) -> ISO step (7..32), where step 14 (0x0e) = ISO 800,
 *                 step 20 (0x14) = ISO 3200, step 26 (0x1a) = ISO 12800.
 *   - 0x253ba24 : EI stop-offset calculator (0..12 = -2.0E .. +2.0E, or -1 -> unexpanded "${v2}.${v3}E").
 *   - 0x1b62f20 : High Base ISO label ResID lookup (0x13->0x6bd 2500, 0x14->0x6be 3200, 0x1a->0x6bf 12800).
 *   - 0x219b910 : Formats stop index 0..12 into "{v2}.{v3}E"; rejects > 12 (unsigned -> -1 fails!).
 *
 * ZERO mutable globals (.data = 0, .bss = 0).
 */

#include <stdint.h>

typedef enum {
    LOG_OFF           = 0,
    LOG_FLEXIBLE_ISO  = 1,
    LOG_CINE_EI_QUICK = 2,
    LOG_CINE_EI       = 3
} log_shooting_t;

typedef enum {
    BASE_ISO_LOW  = 0, /* ISO 800  (step 0x0e = 14) */
    BASE_ISO_HIGH = 1  /* ISO 3200 (step 0x14 = 20) on a7C II */
} base_iso_t;

#define A7CII_LOW_BASE_STEP    14u  /* 0x0e = ISO 800  */
#define A7CII_HIGH_BASE_STEP   20u  /* 0x14 = ISO 3200 */
#define A7CII_QUICK_THRESH_EI  13u  /* 0x0d = ei_enum for ISO 3200 (step 20 - 7) */
#define A7CII_HIGH_BASE_ISO  3200u  /* 0x0c80 (replaces FX3 0x3200 = 12800 at 0x2da9624) */

/* Exact appFw.so 0x48b3038 table: EI enum (0..25) -> ISO step (7..32) */
static const int8_t EI_TO_STEP[26] = {
     7,  8,  9, 10, 11, 12, 13, 14, 15, 16, 17, 18, 19,
    20, 21, 22, 23, 24, 25, 26, 27, 28, 29, 30, 31, 32
};

/* Standard 1/3-EV ISO values corresponding to EI enum 0..25 (step 7..32) */
static const uint32_t EI_TO_ISO[26] = {
      160,   200,   250,   320,   400,   500,   640,   800,  1000,  1250,  1600,  2000,  2500,
     3200,  4000,  5000,  6400,  8000, 10000, 12800, 16000, 20000, 25600, 32000, 40000, 51200
};

/* Exact stop-offset labels for indices 0..12 (-2.0E .. +2.0E in 1/3-stop increments) */
static const int8_t STOP_TENTHS[13] = {
    -20, -17, -13, -10, -7, -3, 0, +3, +7, +10, +13, +17, +20
};

/* Exact replica of appFw.so 0x253b96c */
int cineei_ei_to_step(uint32_t ei_enum) {
    if (ei_enum > 25u) return -1;
    return (int)EI_TO_STEP[ei_enum];
}

uint32_t cineei_ei_to_iso(uint32_t ei_enum) {
    if (ei_enum > 25u) return 0u;
    return EI_TO_ISO[ei_enum];
}

/* Exact replica of appFw.so 0x253ba24: returns 0..12 (-2.0E..+2.0E) or -1 (triggers "${v2}.${v3}E") */
int cineei_calc_stop_idx(log_shooting_t log_mode,
                         base_iso_t base_iso,
                         uint32_t ei_enum,
                         uint32_t high_base_step,
                         uint32_t quick_thresh_ei) {
    int step = cineei_ei_to_step(ei_enum);
    if (step < 0) return -1;

    int idx = -1;
    if (log_mode == LOG_CINE_EI_QUICK) {
        if (ei_enum < quick_thresh_ei) {
            idx = step - 8; /* Low Base 800 (step 14 -> 14 - 8 = 6 -> 0.0E) */
        } else {
            idx = step - (int)high_base_step + 6; /* High Base -> step == high_base_step -> 6 (0.0E) */
        }
    } else if (log_mode == LOG_CINE_EI) {
        if (base_iso == BASE_ISO_LOW) {
            idx = step - 8;
        } else if (base_iso == BASE_ISO_HIGH) {
            idx = step - (int)high_base_step + 6;
        }
    }
    if ((uint32_t)idx > 12u) return -1;
    return idx;
}

/* Exact replica of patched appFw.so 0x1b62f20 (High Base ISO ResID lookup) */
int cineei_high_base_resid(uint32_t high_base_step) {
    if (high_base_step == 0x14u) return 0x6be; /* ISO 3200 (a7C II) */
    if (high_base_step == 0x1au) return 0x6bf; /* ISO 12800 (FX3) */
    return -1;
}

/* Exact replica of cpapp-b.bin 0x8a9646 BaseSens forwarding gate ([0x01aa5277]) */
uint8_t cineei_cpapp_basesens(uint8_t gate_01aa5277, uint32_t requested_base) {
    if (gate_01aa5277 == 0u) return 0xffu; /* Stock a7C II -> forces 0xff (causes ISO 51,200 bug!) */
    return (requested_base == 1u) ? 1u : 2u; /* 1 = Low Base (800), 2 = High Base (3200) */
}

/* Safe selectable menu row predicates for a7C II (800 / 3200) — guarantees 0 "${v2}.${v3}E" states */
int cineei_row_allowed_base_iso(uint32_t row_idx) {
    return (row_idx == 0u || row_idx == 2u); /* Only row 0 (0x6bc ISO 800) & row 2 (0x6be ISO 3200) */
}

int cineei_row_allowed_exp_low(uint32_t ei_enum) {
    /* MID 0x1b6 (14 rows: 0..13). Only 1..13 (ISO 200..3200) stay in [-2.0E..+2.0E] for Base 800 */
    return (ei_enum >= 1u && ei_enum <= 13u);
}

int cineei_row_allowed_exp_high(uint32_t ei_enum) {
    /* MID 0x1b7 (20 rows: 6..25). Only 7..19 (ISO 800..12800) stay in [-2.0E..+2.0E] for Base 3200 */
    return (ei_enum >= 7u && ei_enum <= 19u);
}

int cineei_row_allowed_ei_quick(uint32_t ei_enum) {
    /* MID 0x1b5 (26 rows: 0..25). 1..12 = Low Base (-2.0E..+1.7E), 13..19 = High Base (0.0E..+2.0E) */
    return (ei_enum >= 1u && ei_enum <= 19u);
}

int cineei_stop_tenths(int stop_idx) {
    if ((uint32_t)stop_idx > 12u) return -999;
    return (int)STOP_TENTHS[stop_idx];
}
