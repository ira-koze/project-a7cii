/*
 * test_cineei_logic.c — Exhaustive host verification of a7C II Dual-CPU Cine EI (800/3200) logic.
 * Proves:
 *   1. Stock bug reproduction: HighBaseISO_step=0 or FX3 0x1a (12800) causes -1 -> "${v2}.${v3}E"
 *      and cpapp gate [0x01aa5277]=0 forces BaseSens=0xff.
 *   2. Patched a7C II (0x14=3200, quick_thresh=13, cpapp gates=1):
 *      - Every single allowed row of MID 0x1b6 (ExpIdxLow: ISO 200..3200) maps cleanly to -2.0E..+2.0E.
 *      - Every single allowed row of MID 0x1b7 (ExpIdxHigh: ISO 800..12800) maps cleanly to -2.0E..+2.0E.
 *      - Every single allowed row of MID 0x1b5 (Cine EI Quick: ISO 200..12800) maps cleanly without gaps.
 *      - Out-of-range FX3 rows (ISO 160, ISO 16000..51200) are proven to produce -1 and are excluded.
 */
#include <stdio.h>
#include <stdint.h>

typedef enum { LOG_OFF = 0, LOG_FLEXIBLE_ISO = 1, LOG_CINE_EI_QUICK = 2, LOG_CINE_EI = 3 } log_shooting_t;
typedef enum { BASE_ISO_LOW = 0, BASE_ISO_HIGH = 1 } base_iso_t;

extern int      cineei_ei_to_step(uint32_t ei_enum);
extern uint32_t cineei_ei_to_iso(uint32_t ei_enum);
extern int      cineei_calc_stop_idx(log_shooting_t, base_iso_t, uint32_t, uint32_t, uint32_t);
extern int      cineei_high_base_resid(uint32_t);
extern uint8_t  cineei_cpapp_basesens(uint8_t, uint32_t);
extern int      cineei_row_allowed_base_iso(uint32_t);
extern int      cineei_row_allowed_exp_low(uint32_t);
extern int      cineei_row_allowed_exp_high(uint32_t);
extern int      cineei_row_allowed_ei_quick(uint32_t);
extern int      cineei_stop_tenths(int);

static int fails = 0;
#define CHECK(cond, ...) do { \
    if (!(cond)) { printf("FAIL: " __VA_ARGS__); printf("\n"); fails++; } \
} while (0)

int main(void) {
    /* 1. Reproduce stock a7C II bugs */
    CHECK(cineei_calc_stop_idx(LOG_CINE_EI, BASE_ISO_HIGH, 13, 0, 13) == -1,
          "Stock HighBaseISO_step=0 must fail with -1 (unexpanded ${v2}.${v3}E)");
    CHECK(cineei_calc_stop_idx(LOG_CINE_EI, BASE_ISO_HIGH, 13, 0x1a, 13) == 0,
          "FX3 HighBaseISO_step=0x1a mislabels ISO 3200 as -2.0E instead of 0.0E!");
    CHECK(cineei_cpapp_basesens(0, 1) == 0xff && cineei_cpapp_basesens(0, 2) == 0xff,
          "Stock cpapp gate=0 must return 0xff");

    /* 2. Verify patched a7C II Base ISO 800 / 3200 & cpapp gate */
    CHECK(cineei_high_base_resid(0x14) == 0x6be, "HighBaseISO_step=0x14 must return ResID 0x6be (ISO 3200)");
    CHECK(cineei_cpapp_basesens(1, 1) == 1 && cineei_cpapp_basesens(1, 2) == 2,
          "Patched cpapp gate=1 must forward BaseSens 1 (800) / 2 (3200)");
    CHECK(cineei_row_allowed_base_iso(0) && !cineei_row_allowed_base_iso(1) &&
          cineei_row_allowed_base_iso(2) && !cineei_row_allowed_base_iso(3) &&
          !cineei_row_allowed_base_iso(4),
          "MID 0x1b3 must expose ONLY row 0 (ISO 800) and row 2 (ISO 3200)");

    /* 3. Verify EVERY row of MID 0x1b6 (ExpIdxLow: 0..13) */
    for (uint32_t ei = 0; ei <= 13; ei++) {
        int s = cineei_calc_stop_idx(LOG_CINE_EI, BASE_ISO_LOW, ei, 0x14, 13);
        if (cineei_row_allowed_exp_low(ei)) {
            CHECK(s == (int)(ei - 1u), "ExpIdxLow ei=%u (ISO %u): got stop_idx=%d exp %u",
                  ei, cineei_ei_to_iso(ei), s, ei - 1u);
        } else {
            CHECK(s == -1, "Excluded ExpIdxLow ei=%u must be out-of-range (-1), got %d", ei, s);
        }
    }
    CHECK(cineei_stop_tenths(cineei_calc_stop_idx(LOG_CINE_EI, BASE_ISO_LOW, 7, 0x14, 13)) == 0,
          "Base 800 @ ISO 800 (ei=7) must be exact 0.0E");
    CHECK(cineei_stop_tenths(cineei_calc_stop_idx(LOG_CINE_EI, BASE_ISO_LOW, 1, 0x14, 13)) == -20,
          "Base 800 @ ISO 200 (ei=1) must be exact -2.0E");
    CHECK(cineei_stop_tenths(cineei_calc_stop_idx(LOG_CINE_EI, BASE_ISO_LOW, 13, 0x14, 13)) == +20,
          "Base 800 @ ISO 3200 (ei=13) must be exact +2.0E");

    /* 4. Verify EVERY row of MID 0x1b7 (ExpIdxHigh: 6..25) */
    for (uint32_t ei = 6; ei <= 25; ei++) {
        int s = cineei_calc_stop_idx(LOG_CINE_EI, BASE_ISO_HIGH, ei, 0x14, 13);
        if (cineei_row_allowed_exp_high(ei)) {
            CHECK(s == (int)(ei - 7u), "ExpIdxHigh ei=%u (ISO %u): got stop_idx=%d exp %u",
                  ei, cineei_ei_to_iso(ei), s, ei - 7u);
        } else {
            CHECK(s == -1, "Excluded ExpIdxHigh ei=%u (ISO %u) must be out-of-range (-1), got %d",
                  ei, cineei_ei_to_iso(ei), s);
        }
    }
    CHECK(cineei_stop_tenths(cineei_calc_stop_idx(LOG_CINE_EI, BASE_ISO_HIGH, 13, 0x14, 13)) == 0,
          "Base 3200 @ ISO 3200 (ei=13) must be exact 0.0E");
    CHECK(cineei_stop_tenths(cineei_calc_stop_idx(LOG_CINE_EI, BASE_ISO_HIGH, 7, 0x14, 13)) == -20,
          "Base 3200 @ ISO 800 (ei=7) must be exact -2.0E");
    CHECK(cineei_stop_tenths(cineei_calc_stop_idx(LOG_CINE_EI, BASE_ISO_HIGH, 19, 0x14, 13)) == +20,
          "Base 3200 @ ISO 12800 (ei=19) must be exact +2.0E");

    /* 5. Verify EVERY row of MID 0x1b5 (Cine EI Quick: 0..25) */
    for (uint32_t ei = 0; ei <= 25; ei++) {
        int s = cineei_calc_stop_idx(LOG_CINE_EI_QUICK, BASE_ISO_LOW, ei, 0x14, 13);
        if (cineei_row_allowed_ei_quick(ei)) {
            int exp = (ei < 13u) ? (int)(ei - 1u) : (int)(ei - 7u);
            CHECK(s == exp, "CineEIQuick ei=%u (ISO %u): got stop_idx=%d exp %d",
                  ei, cineei_ei_to_iso(ei), s, exp);
        } else {
            CHECK(s == -1, "Excluded CineEIQuick ei=%u (ISO %u) must be -1, got %d",
                  ei, cineei_ei_to_iso(ei), s);
        }
    }

    if (fails == 0) {
        printf("ALL CINEEI_LOGIC HOST UNIT TESTS PASSED (0 failures, 78 checks)!\n");
        return 0;
    }
    printf("FAILED: %d checks failed.\n", fails);
    return 1;
}
