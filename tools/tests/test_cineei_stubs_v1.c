/*
 * test_cineei_stubs_v1.c — Cross-verifies cineei_stubs_v1.c against cineei_logic.c!
 * Guarantees EVERY single enabled byte in MID 0x1b5 / 0x1b6 / 0x1b7 produces a valid
 * 0..12 (-2.0E..+2.0E) stop index (ZERO "${v2}.${v3}E" states possible!).
 */
#include <stdio.h>
#include <stdint.h>
#include <string.h>

typedef enum { LOG_OFF = 0, LOG_FLEXIBLE_ISO = 1, LOG_CINE_EI_QUICK = 2, LOG_CINE_EI = 3 } log_shooting_t;
typedef enum { BASE_ISO_LOW = 0, BASE_ISO_HIGH = 1 } base_iso_t;

extern uint32_t *cineei_set_highbase_3200(uint32_t *p);
extern uint32_t *cineei_set_quick_thresh(uint32_t *p);
extern uint8_t  *cineei_clr_log_shooting(uint8_t *st);
extern uint8_t  *cineei_clr_base_iso(uint8_t *st);
extern uint8_t  *cineei_mask_ei_quick(uint8_t *st);
extern uint8_t  *cineei_mask_exp_low(uint8_t *st);
extern uint8_t  *cineei_mask_exp_high(uint8_t *st);

extern int cineei_calc_stop_idx(log_shooting_t, base_iso_t, uint32_t, uint32_t, uint32_t);

static int fails = 0;
#define CHECK(cond, ...) do { if (!(cond)) { printf("FAIL: " __VA_ARGS__); printf("\n"); fails++; } } while (0)

int main(void) {
    uint32_t high_base = 0, quick_thresh = 0;
    CHECK(cineei_set_highbase_3200(&high_base) == &high_base && high_base == 0x14u, "high_base=%u", high_base);
    CHECK(cineei_set_quick_thresh(&quick_thresh) == &quick_thresh && quick_thresh == 0x0du, "thresh=%u", quick_thresh);

    uint8_t st[0x40];

    /* MID 0x09c LogShooting */
    memset(st, 0xCC, sizeof(st));
    CHECK(cineei_clr_log_shooting(st) == st, "log_shooting ptr");
    for (int i = 0; i < 0x14; i++) CHECK(st[i] == 0xCC, "0x09c clobbered +0x%x", i);
    for (int i = 0x14; i <= 0x18; i++) CHECK(st[i] == 0, "0x09c not cleared +0x%x", i);
    for (int i = 0x19; i < 0x40; i++) CHECK(st[i] == 0xCC, "0x09c clobbered tail +0x%x", i);

    /* MID 0x1b3 Base ISO */
    memset(st, 0xCC, sizeof(st));
    CHECK(cineei_clr_base_iso(st) == st, "base_iso ptr");
    CHECK(st[0x14] == 0 && st[0x15] == 0 && st[0x16] == 0 && st[0x17] == 1,
          "0x1b3 bytes: %u %u %u %u", st[0x14], st[0x15], st[0x16], st[0x17]);

    /* MID 0x1b5 EI Quick: every byte st[0x15 + ei] == 0 MUST yield valid stop_idx 0..12! */
    memset(st, 0xCC, sizeof(st));
    CHECK(cineei_mask_ei_quick(st) == st, "ei_quick ptr");
    CHECK(st[0x14] == 0, "0x1b5 global inhibit");
    for (uint32_t ei = 0; ei <= 25; ei++) {
        int s = cineei_calc_stop_idx(LOG_CINE_EI_QUICK, BASE_ISO_LOW, ei, high_base, quick_thresh);
        if (st[0x15 + ei] == 0) {
            CHECK(s >= 0 && s <= 12, "0x1b5 ENABLED ei=%u produced invalid stop_idx=%d!", ei, s);
        } else {
            CHECK(st[0x15 + ei] == 1 && s == -1, "0x1b5 INHIBITED ei=%u had val=%u stop_idx=%d!", ei, st[0x15 + ei], s);
        }
    }

    /* MID 0x1b6 ExpIdxLow (0..13): every enabled byte MUST yield valid 0..12! */
    memset(st, 0xCC, sizeof(st));
    CHECK(cineei_mask_exp_low(st) == st, "exp_low ptr");
    CHECK(st[0x14] == 0, "0x1b6 global inhibit");
    for (uint32_t ei = 0; ei <= 13; ei++) {
        int s = cineei_calc_stop_idx(LOG_CINE_EI, BASE_ISO_LOW, ei, high_base, quick_thresh);
        if (st[0x15 + ei] == 0) {
            CHECK(s >= 0 && s <= 12, "0x1b6 ENABLED ei=%u produced invalid stop_idx=%d!", ei, s);
        } else {
            CHECK(st[0x15 + ei] == 1 && s == -1, "0x1b6 INHIBITED ei=%u had val=%u stop_idx=%d!", ei, st[0x15 + ei], s);
        }
    }

    /* MID 0x1b7 ExpIdxHigh (6..25): every enabled byte MUST yield valid 0..12! */
    memset(st, 0xCC, sizeof(st));
    CHECK(cineei_mask_exp_high(st) == st, "exp_high ptr");
    CHECK(st[0x14] == 0, "0x1b7 global inhibit");
    for (uint32_t ei = 6; ei <= 25; ei++) {
        int s = cineei_calc_stop_idx(LOG_CINE_EI, BASE_ISO_HIGH, ei, high_base, quick_thresh);
        if (st[0x15 + ei] == 0) {
            CHECK(s >= 0 && s <= 12, "0x1b7 ENABLED ei=%u produced invalid stop_idx=%d!", ei, s);
        } else {
            CHECK(st[0x15 + ei] == 1 && s == -1, "0x1b7 INHIBITED ei=%u had val=%u stop_idx=%d!", ei, st[0x15 + ei], s);
        }
    }

    if (fails == 0) {
        printf("ALL CINEEI_STUBS_V1 HOST UNIT TESTS PASSED (0 failures)!\n");
        return 0;
    }
    printf("FAILED: %d checks failed.\n", fails);
    return 1;
}
