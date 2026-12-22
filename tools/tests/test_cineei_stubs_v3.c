/*
 * test_cineei_stubs_v3.c — Exhaustive host unit tests for cineei_stubs_v3.c
 * Uses an exact mirror of appFw.so's static .bss layout (0x1dfa0..0x1fb40) to test
 * EVERY mode-aware inhibit, factory NVRAM clamp, wire-ISO lock, and cpapp EV math.
 */
#include <stdio.h>
#include <stdint.h>
#include <string.h>

typedef enum { LOG_OFF = 0, LOG_FLEXIBLE_ISO = 1, LOG_CINE_EI_QUICK = 2, LOG_CINE_EI = 3 } log_shooting_t;
typedef enum { BASE_ISO_LOW = 0, BASE_ISO_HIGH = 1 } base_iso_t;

extern uint32_t *cineei_set_highbase_3200(uint32_t *p);
extern uint32_t *cineei_set_quick_thresh(uint32_t *p);
extern uint8_t  *cineei_clr_log_shooting(uint8_t *st);
extern uint32_t *cineei_get_base_iso(uint32_t *p);
extern uint8_t  *cineei_clr_base_iso(uint8_t *st);
extern uint32_t *cineei_get_ei_quick(uint32_t *p);
extern uint32_t *cineei_get_exp_low(uint32_t *p);
extern uint32_t *cineei_get_exp_high(uint32_t *p);
extern uint8_t  *cineei_mask_ei_quick(uint8_t *st);
extern uint8_t  *cineei_mask_exp_low(uint8_t *st);
extern uint8_t  *cineei_mask_exp_high(uint8_t *st);
extern uint32_t  cineei_resolve_iso_step(uint32_t orig_iso, uint32_t log_shooting, uint32_t base_sens);

extern int cineei_calc_stop_idx(log_shooting_t, base_iso_t, uint32_t, uint32_t, uint32_t);

/* Exact relative byte offsets from 0x1dfa0 in appFw.so static .bss struct (0x7e504d8) */
#define BASE_OFF       0x1dfa0u
#define O_LOG_VAL      (0x1dfa0u - BASE_OFF)
#define O_LOG_ST       (0x1dfa8u - BASE_OFF)
#define O_BASEISO_VAL  (0x1fa18u - BASE_OFF)
#define O_BASEISO_ST   (0x1fa20u - BASE_OFF)
#define O_THRESH_VAL   (0x1fa38u - BASE_OFF)
#define O_EIQUICK_VAL  (0x1fa70u - BASE_OFF)
#define O_EIQUICK_ST   (0x1fa78u - BASE_OFF)
#define O_EXPLOW_VAL   (0x1faa8u - BASE_OFF)
#define O_EXPLOW_ST    (0x1fab0u - BASE_OFF)
#define O_EXPHIGH_VAL  (0x1fae0u - BASE_OFF)
#define O_EXPHIGH_ST   (0x1fae8u - BASE_OFF)

static uint32_t iso_step_to_wire(uint32_t step) {
    if (step == 0u) return 0u;
    return step + 6u; /* 0x05(100)->0x0b, 0x0e(800)->0x14, 0x14(3200)->0x1a */
}
static int cpapp_ei_lut_offset_q8(uint32_t base_wire, uint32_t ei_wire) {
    return ((int)ei_wire - (int)base_wire) * 256 / 3;
}

static int fails = 0;
static int checks = 0;
#define CHECK(cond, ...) do { checks++; if (!(cond)) { printf("FAIL: " __VA_ARGS__); printf("\n"); fails++; } } while (0)

int main(void) {
    /* Exact mock .bss slice covering 0x1dfa0..0x1fb40 (0x1ba0 bytes) */
    static uint8_t bss[0x1c00];
    uint32_t *p_log_val     = (uint32_t *)(bss + O_LOG_VAL);
    uint8_t  *p_log_st      = (uint8_t  *)(bss + O_LOG_ST);
    uint32_t *p_baseiso_val = (uint32_t *)(bss + O_BASEISO_VAL);
    uint8_t  *p_baseiso_st  = (uint8_t  *)(bss + O_BASEISO_ST);
    uint32_t *p_thresh_val  = (uint32_t *)(bss + O_THRESH_VAL);
    uint32_t *p_eiquick_val = (uint32_t *)(bss + O_EIQUICK_VAL);
    uint8_t  *p_eiquick_st  = (uint8_t  *)(bss + O_EIQUICK_ST);
    uint32_t *p_explow_val  = (uint32_t *)(bss + O_EXPLOW_VAL);
    uint8_t  *p_explow_st   = (uint8_t  *)(bss + O_EXPLOW_ST);
    uint32_t *p_exphigh_val = (uint32_t *)(bss + O_EXPHIGH_VAL);
    uint8_t  *p_exphigh_st  = (uint8_t  *)(bss + O_EXPHIGH_ST);

    uint32_t high_base = 0;
    CHECK(cineei_set_highbase_3200(&high_base) == &high_base && high_base == 0x14u, "high_base=%u", high_base);
    CHECK(cineei_set_quick_thresh(p_thresh_val) == p_thresh_val && *p_thresh_val == 0x0du, "thresh=%u", *p_thresh_val);

    /* 1. LogShooting inhibit preservation: mirrors Flexible ISO st[0x16] to st[0x17..18] without smashing st[0x14..16] */
    for (uint8_t g_inh = 0; g_inh <= 1; g_inh++) {
        for (uint8_t off_inh = 0; off_inh <= 1; off_inh++) {
            for (uint8_t flex_inh = 0; flex_inh <= 1; flex_inh++) {
                memset(p_log_st, 0xCC, 0x30);
                p_log_st[0x14] = g_inh;
                p_log_st[0x15] = off_inh;
                p_log_st[0x16] = flex_inh;
                p_log_st[0x17] = 1u; /* stock a7C II inhibits Cine EI Quick */
                p_log_st[0x18] = 1u; /* stock a7C II inhibits Cine EI */
                CHECK(cineei_clr_log_shooting(p_log_st) == p_log_st, "log_st ptr");
                CHECK(p_log_st[0x14] == g_inh,    "preserve global inh");
                CHECK(p_log_st[0x15] == off_inh,  "preserve Off inh");
                CHECK(p_log_st[0x16] == flex_inh, "preserve Flex inh");
                CHECK(p_log_st[0x17] == flex_inh, "Quick mirrors Flex inh");
                CHECK(p_log_st[0x18] == flex_inh, "Cine EI mirrors Flex inh");
            }
        }
    }

    /* 2. Mode-aware inhibits across ALL (log_mode=0..4, log_inh=0..1, base_iso=0..2) */
    for (uint32_t log_mode = 0; log_mode <= 4; log_mode++) {
        for (uint8_t log_inh = 0; log_inh <= 1; log_inh++) {
            for (uint32_t base_iso = 0; base_iso <= 2; base_iso++) {
                memset(bss, 0xCC, sizeof(bss));
                *p_log_val     = log_mode;
                p_log_st[0x14] = log_inh;
                *p_baseiso_val = base_iso;
                *p_thresh_val  = 0x0du;

                /* BaseISO inhibit: enabled ONLY when log_mode == 3 && log_inh == 0! */
                CHECK(cineei_clr_base_iso(p_baseiso_st) == p_baseiso_st, "baseiso_st ptr");
                uint8_t want_bi_inh = (log_mode == 3u && log_inh == 0u) ? 0u : 1u;
                CHECK(p_baseiso_st[0x14] == want_bi_inh,
                      "BaseISO global inh log=%u log_inh=%u -> got=%u want=%u",
                      log_mode, log_inh, p_baseiso_st[0x14], want_bi_inh);
                CHECK(p_baseiso_st[0x15] == 0u && p_baseiso_st[0x16] == 0u && p_baseiso_st[0x17] == 1u,
                      "BaseISO item mask corrupted");

                /* EIQuick inhibit: enabled ONLY when log_mode == 2 && log_inh == 0! */
                CHECK(cineei_mask_ei_quick(p_eiquick_st) == p_eiquick_st, "eiquick_st ptr");
                CHECK(p_eiquick_st[0x14] == (uint8_t)!(log_mode == 2u && log_inh == 0u),
                      "EIQuick global inh log=%u log_inh=%u", log_mode, log_inh);
                for (uint32_t ei = 0; ei <= 25; ei++) {
                    int s = cineei_calc_stop_idx(LOG_CINE_EI_QUICK, BASE_ISO_LOW, ei, high_base, 0x0du);
                    if (p_eiquick_st[0x15 + ei] == 0u) CHECK(s >= 0 && s <= 12, "0x1b5 ei=%u s=%d", ei, s);
                    else CHECK(p_eiquick_st[0x15 + ei] == 1u && s == -1, "0x1b5 inhib ei=%u", ei);
                }

                /* ExpLow inhibit: enabled ONLY when log_mode == 3 && log_inh == 0 && base_iso != 1 (factory 2 -> Low)! */
                CHECK(cineei_mask_exp_low(p_explow_st) == p_explow_st, "explow_st ptr");
                CHECK(p_explow_st[0x14] == (uint8_t)!(log_mode == 3u && log_inh == 0u && base_iso != 1u),
                      "ExpLow global inh log=%u log_inh=%u bi=%u", log_mode, log_inh, base_iso);
                for (uint32_t ei = 0; ei <= 13; ei++) {
                    int s = cineei_calc_stop_idx(LOG_CINE_EI, BASE_ISO_LOW, ei, high_base, 0x0du);
                    if (p_explow_st[0x15 + ei] == 0u) CHECK(s >= 0 && s <= 12, "0x1b6 ei=%u s=%d", ei, s);
                    else CHECK(p_explow_st[0x15 + ei] == 1u && s == -1, "0x1b6 inhib ei=%u", ei);
                }

                /* ExpHigh inhibit: enabled ONLY when log_mode == 3 && log_inh == 0 && base_iso == 1! */
                CHECK(cineei_mask_exp_high(p_exphigh_st) == p_exphigh_st, "exphigh_st ptr");
                CHECK(p_exphigh_st[0x14] == (uint8_t)!(log_mode == 3u && log_inh == 0u && base_iso == 1u),
                      "ExpHigh global inh log=%u log_inh=%u bi=%u", log_mode, log_inh, base_iso);
                for (uint32_t ei = 6; ei <= 25; ei++) {
                    int s = cineei_calc_stop_idx(LOG_CINE_EI, BASE_ISO_HIGH, ei, high_base, 0x0du);
                    if (p_exphigh_st[0x15 + ei] == 0u) CHECK(s >= 0 && s <= 12, "0x1b7 ei=%u s=%d", ei, s);
                    else CHECK(p_exphigh_st[0x15 + ei] == 1u && s == -1, "0x1b7 inhib ei=%u", ei);
                }
            }
        }
    }

    /* 3. Factory NVRAM value clamps (0x02cf1023=0x02, 0x02cf1027=0x19, 0x02cf102b=0x19) */
    for (uint32_t log_mode = 0; log_mode <= 3; log_mode++) {
        for (uint32_t v = 0; v <= 3; v++) {
            *p_log_val = log_mode;
            *p_baseiso_val = v;
            CHECK(cineei_get_base_iso(p_baseiso_val) == p_baseiso_val, "baseiso_val ptr");
            uint32_t want = (log_mode == 3u && v >= 2u) ? 0u : v;
            CHECK(*p_baseiso_val == want, "BaseISO clamp log=%u v=%u -> got=%u want=%u", log_mode, v, *p_baseiso_val, want);
        }
    }
    for (uint32_t v = 0; v <= 30; v++) {
        *p_eiquick_val = v;
        CHECK(cineei_get_ei_quick(p_eiquick_val) == p_eiquick_val, "eiquick_val ptr");
        uint32_t want_q = (v >= 1u && v <= 19u) ? v : 7u;
        CHECK(*p_eiquick_val == want_q, "EIQuick clamp v=%u -> got=%u want=%u", v, *p_eiquick_val, want_q);

        *p_explow_val = v;
        CHECK(cineei_get_exp_low(p_explow_val) == p_explow_val, "explow_val ptr");
        uint32_t want_l = (v >= 1u && v <= 13u) ? v : 7u;
        CHECK(*p_explow_val == want_l, "ExpLow clamp v=%u -> got=%u want=%u", v, *p_explow_val, want_l);

        *p_exphigh_val = v;
        CHECK(cineei_get_exp_high(p_exphigh_val) == p_exphigh_val, "exphigh_val ptr");
        uint32_t want_h = (v >= 7u && v <= 19u) ? v : 13u;
        CHECK(*p_exphigh_val == want_h, "ExpHigh clamp v=%u -> got=%u want=%u", v, *p_exphigh_val, want_h);
    }

    /* 4. Exact user live-bug regression scenarios */
    /* 4a. Cine EI Quick: Base ISO tile is inhibited (non-clickable), preventing BaseSens/EI_Active corruption */
    *p_log_val = LOG_CINE_EI_QUICK;
    p_log_st[0x14] = 0u;
    *p_eiquick_val = 7u;  /* EI = 800 */
    *p_exphigh_val = 25u; /* factory NVRAM 0x19 = ISO 51200 */
    cineei_clr_base_iso(p_baseiso_st);
    CHECK(p_baseiso_st[0x14] == 1u, "REPRO 4a: Base ISO MUST be inhibited in Cine EI Quick!");
    /* 4b. Manual Cine EI from factory NVRAM: BaseISO=2 -> 0 (no 0x1b65a8c assert), switching to 3200 clamps ExpHigh 25 -> 13 (0.00 EV, zero grain!) */
    *p_log_val = LOG_CINE_EI;
    *p_baseiso_val = 2u;
    *p_exphigh_val = 25u;
    cineei_get_base_iso(p_baseiso_val);
    cineei_get_exp_high(p_exphigh_val);
    cineei_clr_base_iso(p_baseiso_st);
    CHECK(*p_baseiso_val == 0u && p_baseiso_st[0x14] == 0u, "REPRO 4b: Manual Cine EI starts cleanly on Base 800, clickable!");
    CHECK(*p_exphigh_val == 13u, "REPRO 4b: ExpHigh factory 25 (ISO 51200) clamped to 13 (ISO 3200)!");
    uint32_t high_wire_repro = iso_step_to_wire(cineei_resolve_iso_step(0u, LOG_CINE_EI, 2u));
    uint32_t ei_wire_repro   = iso_step_to_wire(*p_exphigh_val + 7u); /* ei_enum 13 -> step 0x14 -> wire 0x1a */
    CHECK(cpapp_ei_lut_offset_q8(high_wire_repro, ei_wire_repro) == 0, "REPRO 4b: First switch to Base 3200 MUST be 0.00 EV!");

    /* 4c. Dual Native ISO L=2500 (+1.67 EV push on LCG 800) vs H=3200 (0.00 EV clean HCG 3200) */
    uint32_t low_wire  = iso_step_to_wire(cineei_resolve_iso_step(0u, LOG_CINE_EI_QUICK, 1u));
    uint32_t high_wire = iso_step_to_wire(cineei_resolve_iso_step(5u, LOG_CINE_EI_QUICK, 2u));
    CHECK(low_wire  == 0x14u, "Low base wire = 0x%x (ISO 800 LCG)", low_wire);
    CHECK(high_wire == 0x1au, "High base wire = 0x%x (ISO 3200 HCG)", high_wire);
    CHECK(cpapp_ei_lut_offset_q8(low_wire,  0x19u) == +426, "EI 2500(L) @ Base 800 != +1.67 EV (+426 Q8)");
    CHECK(cpapp_ei_lut_offset_q8(high_wire, 0x1au) == 0,    "EI 3200(H) @ Base 3200 != 0.00 EV (0 Q8)");

    /* 5. Exhaustive Dual-CPU wire ISO lock tests (672 combinations) */
    for (uint32_t log_s = 0; log_s <= 4; log_s++) {
        for (uint32_t bsens = 0; bsens <= 3; bsens++) {
            for (uint32_t orig = 0; orig <= 41; orig++) {
                uint32_t got = cineei_resolve_iso_step(orig, log_s, bsens);
                uint32_t want = orig;
                if ((log_s == 2u || log_s == 3u) && bsens == 1u) want = 0x0eu;
                if ((log_s == 2u || log_s == 3u) && bsens == 2u) want = 0x14u;
                CHECK(got == want, "log=%u bsens=%u orig=%u -> got=%u want=%u", log_s, bsens, orig, got, want);
            }
        }
    }

    /* 6. Standard EV checkpoints & clean exit */
    CHECK(cpapp_ei_lut_offset_q8(low_wire,  0x14u) == 0,    "800@800 != 0 EV");
    CHECK(cpapp_ei_lut_offset_q8(low_wire,  0x11u) == -256, "400@800 != -1.0 EV");
    CHECK(cpapp_ei_lut_offset_q8(low_wire,  0x17u) == +256, "1600@800 != +1.0 EV");
    CHECK(cpapp_ei_lut_offset_q8(high_wire, 0x17u) == -256, "1600@3200 != -1.0 EV");
    CHECK(cpapp_ei_lut_offset_q8(high_wire, 0x1du) == +256, "6400@3200 != +1.0 EV");
    CHECK(cineei_resolve_iso_step(0u, 0u, 0u) == 0u,  "Off preserves Auto ISO");
    CHECK(cineei_resolve_iso_step(5u, 1u, 0u) == 5u,  "Flex preserves ISO 100");
    CHECK(cineei_resolve_iso_step(26u, 1u, 1u) == 26u, "Flex preserves ISO 12800 even if stale bsens");

    if (fails == 0) {
        printf("ALL CINEEI_STUBS_V3 HOST UNIT TESTS PASSED (%d checks, 0 failures)!\n", checks);
        return 0;
    }
    printf("FAILED: %d/%d checks failed.\n", fails, checks);
    return 1;
}
