/*
 * test_cineei_stubs_v4.c — Exhaustive host unit tests for cineei_stubs_v4.c
 * Uses an exact mirror of appFw.so's static .bss layout (0x7e6e000..0x7eed000) to test:
 *   1. All v3 mode-aware inhibits & LogShooting native inhibit preservation
 *   2. All 6 factory-NVRAM pointer getters + ALL 10 direct-ADRP property-table 0x5584c10 q[4] getters
 *   3. EI_Active (prop 0x1e02) dirty v2 NVRAM 0x19 -> 7/13 clamp (both ptr & raw q[4] getters)
 *   4. StopEV_1e0e / StopEV_Low / StopEV_High live-sync on Base ISO toggle & boot (both ptr & raw q[4])
 *   5. v4 dual wire-ISO trampolines (PID 0x4029 @ 0x352a678 + IPC 0x200d/0x15f @ 0x34efc24):
 *      - Still mode (movie_mode==0) NEVER locks ISO & forces BaseSens=Off
 *      - Movie Off/Flex NEVER locks ISO & clears stale BaseSens -> Off
 *      - Movie Cine EI / Quick locks ALL 6 IPC 0x200d/0x15f callers & PID 0x4029 to 800/3200
 *      - Transition fallback (BaseSens==0 while Movie Cine EI/Quick) derives matched (ISO, BaseSens)
 *   6. Exact 4K 24p horizontal-banding regression (MLUT ratio = (ei<<9)/base_iso stays within +/-2 EV!)
 */
#include <stdio.h>
#include <stdint.h>
#include <string.h>

typedef enum { LOG_OFF = 0, LOG_FLEXIBLE_ISO = 1, LOG_CINE_EI_QUICK = 2, LOG_CINE_EI = 3 } log_shooting_t;
typedef enum { BASE_ISO_LOW = 0, BASE_ISO_HIGH = 1 } base_iso_t;

typedef struct {
    uint32_t iso_step;
    uint32_t base_sens;
} cineei_wire_res_t;

typedef struct {
    uint8_t wire_level;
    uint8_t mag_key;
} cineei_peaking_res_t;

extern uint32_t *cineei_set_highbase_3200(uint32_t *p);
extern uint32_t *cineei_set_quick_thresh(uint32_t *p);
extern uint8_t  *cineei_clr_log_shooting(uint8_t *st);
extern uint32_t *cineei_get_base_iso(uint32_t *p);
extern uint8_t  *cineei_clr_base_iso(uint8_t *st);
extern uint32_t *cineei_get_ei_quick(uint32_t *p);
extern uint32_t *cineei_get_exp_low(uint32_t *p);
extern uint32_t *cineei_get_exp_high(uint32_t *p);
extern uint32_t *cineei_get_ei_active(uint32_t *p);
extern uint8_t  *cineei_mask_ei_quick(uint8_t *st);
extern uint8_t  *cineei_mask_exp_low(uint8_t *st);
extern uint8_t  *cineei_mask_exp_high(uint8_t *st);
extern uint32_t *cineei_get_stopev_quick(uint32_t *p);
extern uint32_t *cineei_get_stopev_low(uint32_t *p);
extern uint32_t *cineei_get_stopev_high(uint32_t *p);

extern uint32_t  cineei_raw_base_iso(uint8_t *page);
extern uint32_t  cineei_raw_quick_thresh(uint8_t *page);
extern uint32_t  cineei_raw_ei_quick(uint8_t *page);
extern uint32_t  cineei_raw_exp_low(uint8_t *page);
extern uint32_t  cineei_raw_exp_high(uint8_t *page);
extern uint32_t  cineei_raw_ei_active(uint8_t *page);
extern uint32_t  cineei_raw_highbase(uint8_t *page);
extern uint32_t  cineei_raw_stopev_quick(uint8_t *page);
extern uint32_t  cineei_raw_stopev_low(uint8_t *page);
extern uint32_t  cineei_raw_stopev_high(uint8_t *page);
extern uint32_t  cineei_set_raw_base_iso(uint8_t *page);
extern uint32_t  cineei_set_raw_quick_thresh(uint8_t *page);
extern uint32_t  cineei_set_raw_ei_quick(uint8_t *page);
extern uint32_t  cineei_set_raw_exp_low(uint8_t *page);
extern uint32_t  cineei_set_raw_exp_high(uint8_t *page);

extern cineei_wire_res_t cineei_resolve_v4(
    uint32_t orig_iso, uint32_t movie_mode, uint32_t log_shooting, uint32_t base_sens,
    uint32_t base_iso_clamped, uint32_t ei_quick_clamped
);
extern cineei_peaking_res_t cineei_resolve_peaking_v4(
    uint8_t peaking_disp, uint8_t orig_wire_level, uint8_t orig_mag_key,
    uint32_t movie_mode, uint32_t log_shooting,
    uint32_t base_iso_clamped, uint32_t ei_quick_clamped, uint32_t exp_low_clamped, uint32_t exp_high_clamped
);
extern int cineei_calc_stop_idx(log_shooting_t, base_iso_t, uint32_t, uint32_t, uint32_t);

/* Full page-aligned mirror of appFw.so .bss slice 0x7e6e000..0x7eed000 (0x7f000 bytes) */
#define VA_BASE           0x7e6e000u
#define VA_OFF(va)        ((va) - VA_BASE)

#define VA_LOG_VAL        0x7e6e478u
#define VA_LOG_ST         0x7e6e480u
#define VA_PAGE_7E6F      0x7e6f000u
#define VA_BASEISO_VAL    0x7e6fef0u
#define VA_BASEISO_ST     0x7e6fef8u
#define VA_THRESH_VAL     0x7e6ff10u
#define VA_EIQUICK_VAL    0x7e6ff48u
#define VA_EIQUICK_ST     0x7e6ff50u
#define VA_EXPLOW_VAL     0x7e6ff80u
#define VA_EXPLOW_ST      0x7e6ff88u
#define VA_EXPHIGH_VAL    0x7e6ffb8u
#define VA_EXPHIGH_ST     0x7e6ffc0u
#define VA_PAGE_7EEB      0x7eeb000u
#define VA_EIACTIVE_VAL   0x7eebf58u
#define VA_HIGHBASE_VAL   0x7eebf90u
#define VA_BASESENS_VAL   0x7eebfd8u
#define VA_PAGE_7EEC      0x7eec000u
#define VA_STOPEVQ_VAL    0x7eec1c8u
#define VA_STOPEVL_VAL    0x7eec1f8u
#define VA_STOPEVH_VAL    0x7eec228u

static uint32_t iso_step_to_wire(uint32_t step) {
    if (step == 0u) return 0u;
    return step + 6u; /* 0x0e(800)->0x14, 0x14(3200)->0x1a */
}
static int cpapp_ei_lut_offset_q8(uint32_t base_wire, uint32_t ei_wire) {
    return ((int)ei_wire - (int)base_wire) * 256 / 3;
}
/* Exact numeric ISO table matching appFw 0x4c67038[step-1] for key steps */
static uint32_t step_to_numeric_iso(uint32_t step) {
    if (step == 0x05u) return 100u;
    if (step == 0x08u) return 200u;
    if (step == 0x0eu) return 800u;
    if (step == 0x14u) return 3200u;
    if (step == 0x1au) return 12800u;
    return 100u;
}
/* Exact cpapp ddl_VfxSetMlutEIGain ratio = (ei << 9) / base_iso (0x200 = 0 EV, 0x800 = +2 EV, 0x80 = -2 EV) */
static uint32_t cpapp_mlut_ratio(uint32_t ei_num, uint32_t base_num) {
    return (ei_num << 9) / base_num;
}

static int fails = 0;
static int checks = 0;
#define CHECK(cond, ...) do { checks++; if (!(cond)) { printf("FAIL: " __VA_ARGS__); printf("\n"); fails++; } } while (0)

int main(void) {
    static uint8_t bss[0x7f000];
    uint32_t *p_log_val      = (uint32_t *)(bss + VA_OFF(VA_LOG_VAL));
    uint8_t  *p_log_st       = (uint8_t  *)(bss + VA_OFF(VA_LOG_ST));
    uint8_t  *pg_7e6f        = (uint8_t  *)(bss + VA_OFF(VA_PAGE_7E6F));
    uint32_t *p_baseiso_val  = (uint32_t *)(bss + VA_OFF(VA_BASEISO_VAL));
    uint8_t  *p_baseiso_st   = (uint8_t  *)(bss + VA_OFF(VA_BASEISO_ST));
    uint32_t *p_thresh_val   = (uint32_t *)(bss + VA_OFF(VA_THRESH_VAL));
    uint32_t *p_thresh_set   = (uint32_t *)(bss + VA_OFF(VA_THRESH_VAL + 8u));
    uint32_t *p_eiquick_val  = (uint32_t *)(bss + VA_OFF(VA_EIQUICK_VAL));
    uint8_t  *p_eiquick_st   = (uint8_t  *)(bss + VA_OFF(VA_EIQUICK_ST));
    uint32_t *p_explow_val   = (uint32_t *)(bss + VA_OFF(VA_EXPLOW_VAL));
    uint8_t  *p_explow_st    = (uint8_t  *)(bss + VA_OFF(VA_EXPLOW_ST));
    uint32_t *p_exphigh_val  = (uint32_t *)(bss + VA_OFF(VA_EXPHIGH_VAL));
    uint8_t  *p_exphigh_st   = (uint8_t  *)(bss + VA_OFF(VA_EXPHIGH_ST));
    uint32_t *p_log_set      = (uint32_t *)(bss + VA_OFF(VA_LOG_ST));
    uint32_t *p_baseiso_set  = (uint32_t *)(bss + VA_OFF(VA_BASEISO_ST));
    uint32_t *p_eiquick_set  = (uint32_t *)(bss + VA_OFF(VA_EIQUICK_ST));
    uint32_t *p_explow_set   = (uint32_t *)(bss + VA_OFF(VA_EXPLOW_ST));
    uint32_t *p_exphigh_set  = (uint32_t *)(bss + VA_OFF(VA_EXPHIGH_ST));
    uint8_t  *pg_7eeb        = (uint8_t  *)(bss + VA_OFF(VA_PAGE_7EEB));
    uint32_t *p_eiactive_val = (uint32_t *)(bss + VA_OFF(VA_EIACTIVE_VAL));
    uint32_t *p_highbase_val = (uint32_t *)(bss + VA_OFF(VA_HIGHBASE_VAL));
    uint32_t *p_basesens_val = (uint32_t *)(bss + VA_OFF(VA_BASESENS_VAL));
    uint8_t  *pg_7eec        = (uint8_t  *)(bss + VA_OFF(VA_PAGE_7EEC));
    uint32_t *p_stopevq_val  = (uint32_t *)(bss + VA_OFF(VA_STOPEVQ_VAL));
    uint32_t *p_stopevl_val  = (uint32_t *)(bss + VA_OFF(VA_STOPEVL_VAL));
    uint32_t *p_stopevh_val  = (uint32_t *)(bss + VA_OFF(VA_STOPEVH_VAL));

    memset(bss, 0xCC, sizeof(bss));

    /* 1. HighBase & QuickThresh pointer AND raw q[4] getters */
    *p_highbase_val = 0x1au; /* stock 12800 */
    CHECK(cineei_set_highbase_3200(p_highbase_val) == p_highbase_val && *p_highbase_val == 0x14u, "highbase ptr");
    *p_highbase_val = 0x1au;
    CHECK(cineei_raw_highbase(pg_7eeb) == 0x14u && *p_highbase_val == 0x14u, "highbase raw q[4]");

    *p_thresh_val = 0x13u; /* stock 12800 */
    CHECK(cineei_set_quick_thresh(p_thresh_val) == p_thresh_val && *p_thresh_val == 0x0du, "thresh ptr");
    *p_thresh_val = 0x13u;
    CHECK(cineei_raw_quick_thresh(pg_7e6f) == 0x0du && *p_thresh_val == 0x0du, "thresh raw .act");
    *p_thresh_set = 0x13u;
    CHECK(cineei_set_raw_quick_thresh(pg_7e6f) == 0x0du && *p_thresh_set == 0x0du, "thresh raw .set (HAITA)");

    /* 2. LogShooting inhibit preservation */
    for (uint8_t g_inh = 0; g_inh <= 1; g_inh++) {
        for (uint8_t off_inh = 0; off_inh <= 1; off_inh++) {
            for (uint8_t flex_inh = 0; flex_inh <= 1; flex_inh++) {
                p_log_st[0x14] = g_inh;
                p_log_st[0x15] = off_inh;
                p_log_st[0x16] = flex_inh;
                p_log_st[0x17] = 1u;
                p_log_st[0x18] = 1u;
                CHECK(cineei_clr_log_shooting(p_log_st) == p_log_st, "log_st ptr");
                CHECK(p_log_st[0x14] == g_inh && p_log_st[0x15] == off_inh && p_log_st[0x16] == flex_inh, "preserve");
                CHECK(p_log_st[0x17] == flex_inh && p_log_st[0x18] == flex_inh, "mirror Quick/CineEI");
            }
        }
    }

    /* 3. Mode-aware inhibits across ALL (log_mode=0..4, log_inh=0..1, base_iso=0..2) */
    for (uint32_t log_mode = 0; log_mode <= 4; log_mode++) {
        for (uint8_t log_inh = 0; log_inh <= 1; log_inh++) {
            for (uint32_t base_iso = 0; base_iso <= 2; base_iso++) {
                *p_log_val     = log_mode;
                p_log_st[0x14] = log_inh;
                *p_baseiso_val = base_iso;
                *p_thresh_val  = 0x0du;
                *p_highbase_val = 0x14u;

                CHECK(cineei_clr_base_iso(p_baseiso_st) == p_baseiso_st, "baseiso_st");
                CHECK(p_baseiso_st[0x14] == (uint8_t)!(log_mode == 3u && log_inh == 0u), "BaseISO inh");
                CHECK(p_baseiso_st[0x15] == 0u && p_baseiso_st[0x16] == 0u && p_baseiso_st[0x17] == 1u, "BaseISO items");

                CHECK(cineei_mask_ei_quick(p_eiquick_st) == p_eiquick_st, "eiquick_st");
                CHECK(p_eiquick_st[0x14] == (uint8_t)!(log_mode == 2u && log_inh == 0u), "EIQuick inh");
                for (uint32_t ei = 0; ei <= 25; ei++) {
                    int s = cineei_calc_stop_idx(LOG_CINE_EI_QUICK, BASE_ISO_LOW, ei, 0x14u, 0x0du);
                    if (p_eiquick_st[0x15 + ei] == 0u) CHECK(s >= 0 && s <= 12, "0x1b5 ei=%u", ei);
                    else CHECK(p_eiquick_st[0x15 + ei] == 1u && s == -1, "0x1b5 inhib ei=%u", ei);
                }

                CHECK(cineei_mask_exp_low(p_explow_st) == p_explow_st, "explow_st");
                CHECK(p_explow_st[0x14] == (uint8_t)!(log_mode == 3u && log_inh == 0u && base_iso != 1u), "ExpLow inh");
                for (uint32_t ei = 0; ei <= 13; ei++) {
                    int s = cineei_calc_stop_idx(LOG_CINE_EI, BASE_ISO_LOW, ei, 0x14u, 0x0du);
                    if (p_explow_st[0x15 + ei] == 0u) CHECK(s >= 0 && s <= 12, "0x1b6 ei=%u", ei);
                    else CHECK(p_explow_st[0x15 + ei] == 1u && s == -1, "0x1b6 inhib ei=%u", ei);
                }

                CHECK(cineei_mask_exp_high(p_exphigh_st) == p_exphigh_st, "exphigh_st");
                CHECK(p_exphigh_st[0x14] == (uint8_t)!(log_mode == 3u && log_inh == 0u && base_iso == 1u), "ExpHigh inh");
                for (uint32_t ei = 6; ei <= 25; ei++) {
                    int s = cineei_calc_stop_idx(LOG_CINE_EI, BASE_ISO_HIGH, ei, 0x14u, 0x0du);
                    if (p_exphigh_st[0x15 + ei] == 0u) CHECK(s >= 0 && s <= 12, "0x1b7 ei=%u", ei);
                    else CHECK(p_exphigh_st[0x15 + ei] == 1u && s == -1, "0x1b7 inhib ei=%u", ei);
                }
            }
        }
    }

    /* 4. Factory NVRAM clamps on ptr getters, raw .act (+0x28), AND raw .set (+0x20, HAITA 0x28bb0c8!) */
    for (uint32_t log_act = 0; log_act <= 3; log_act++) {
        for (uint32_t log_set = 0; log_set <= 3; log_set++) {
            for (uint32_t v = 0; v <= 3; v++) {
                uint32_t want_act = (log_act == 3u && v >= 2u) ? 0u : v;
                uint32_t want_set = ((log_act == 3u || log_set == 3u) && v >= 2u) ? 0u : v;
                *p_log_val = log_act;
                *p_log_set = log_set;
                *p_baseiso_val = v;
                CHECK(cineei_get_base_iso(p_baseiso_val) == p_baseiso_val && *p_baseiso_val == want_act, "BaseISO ptr");
                *p_baseiso_val = v;
                CHECK(cineei_raw_base_iso(pg_7e6f) == want_act && *p_baseiso_val == want_act, "BaseISO raw .act");
                *p_baseiso_set = v;
                CHECK(cineei_set_raw_base_iso(pg_7e6f) == want_set && *p_baseiso_set == want_set, "BaseISO raw .set");
            }
        }
    }
    for (uint32_t v = 0; v <= 30; v++) {
        uint32_t want_q = (v >= 1u && v <= 19u) ? v : 7u;
        *p_eiquick_val = v;
        CHECK(cineei_get_ei_quick(p_eiquick_val) == p_eiquick_val && *p_eiquick_val == want_q, "EIQuick ptr");
        *p_eiquick_val = v;
        CHECK(cineei_raw_ei_quick(pg_7e6f) == want_q && *p_eiquick_val == want_q, "EIQuick raw .act");
        *p_eiquick_set = v;
        CHECK(cineei_set_raw_ei_quick(pg_7e6f) == want_q && *p_eiquick_set == want_q, "EIQuick raw .set");

        uint32_t want_l = (v >= 1u && v <= 13u) ? v : 7u;
        *p_explow_val = v;
        CHECK(cineei_get_exp_low(p_explow_val) == p_explow_val && *p_explow_val == want_l, "ExpLow ptr");
        *p_explow_val = v;
        CHECK(cineei_raw_exp_low(pg_7e6f) == want_l && *p_explow_val == want_l, "ExpLow raw .act");
        *p_explow_set = v;
        CHECK(cineei_set_raw_exp_low(pg_7e6f) == want_l && *p_explow_set == want_l, "ExpLow raw .set");

        uint32_t want_h = (v >= 7u && v <= 19u) ? v : 13u;
        *p_exphigh_val = v;
        CHECK(cineei_get_exp_high(p_exphigh_val) == p_exphigh_val && *p_exphigh_val == want_h, "ExpHigh ptr");
        *p_exphigh_val = v;
        CHECK(cineei_raw_exp_high(pg_7e6f) == want_h && *p_exphigh_val == want_h, "ExpHigh raw .act");
        *p_exphigh_set = v;
        CHECK(cineei_set_raw_exp_high(pg_7e6f) == want_h && *p_exphigh_set == want_h, "ExpHigh raw .set");
    }

    /* 5. EI_Active (prop 0x1e02) dirty v2 NVRAM 0x19 -> 7/13 clamp (both ptr & raw q[4]) */
    for (uint32_t bs = 0; bs <= 3; bs++) {
        for (uint32_t v = 0; v <= 30; v++) {
            uint32_t want_a = (v >= 1u && v <= 19u) ? v : ((bs == 2u) ? 13u : 7u);
            *p_basesens_val = bs;
            *p_eiactive_val = v;
            CHECK(cineei_get_ei_active(p_eiactive_val) == p_eiactive_val && *p_eiactive_val == want_a,
                  "EI_Active ptr bs=%u v=%u", bs, v);
            *p_eiactive_val = v;
            CHECK(cineei_raw_ei_active(pg_7eeb) == want_a && *p_eiactive_val == want_a,
                  "EI_Active raw bs=%u v=%u", bs, v);
        }
    }

    /* 6. StopEV_1e0e / StopEV_Low / StopEV_High live sync (both ptr & raw q[4]) */
    /* 6a. Quick (LogShooting == 2): matches cineei_calc_stop_idx for every valid & dirty EIQuick */
    for (uint32_t q = 0; q <= 25; q++) {
        uint32_t qc = (q >= 1u && q <= 19u) ? q : 7u;
        int want_s = cineei_calc_stop_idx(LOG_CINE_EI_QUICK, BASE_ISO_LOW, qc, 0x14u, 0x0du);
        *p_log_val = LOG_CINE_EI_QUICK;
        *p_eiquick_val = q;
        *p_stopevq_val = 0xffffffffu;
        CHECK(cineei_get_stopev_quick(p_stopevq_val) == p_stopevq_val && *p_stopevq_val == (uint32_t)want_s,
              "StopEV_Quick ptr q=%u got=%u want=%d", q, *p_stopevq_val, want_s);
        *p_stopevq_val = 0xffffffffu;
        CHECK(cineei_raw_stopev_quick(pg_7eec) == (uint32_t)want_s && *p_stopevq_val == (uint32_t)want_s,
              "StopEV_Quick raw q=%u", q);
    }
    /* 6b. Manual Cine EI (LogShooting == 3): SetBaseISO never updates StopEV_Low/High; getters keep them live! */
    for (uint32_t l = 0; l <= 25; l++) {
        uint32_t lc = (l >= 1u && l <= 13u) ? l : 7u;
        int want_sl = cineei_calc_stop_idx(LOG_CINE_EI, BASE_ISO_LOW, lc, 0x14u, 0x0du);
        *p_log_val = LOG_CINE_EI;
        *p_explow_val = l;
        *p_stopevl_val = 99u; /* stale */
        CHECK(cineei_get_stopev_low(p_stopevl_val) == p_stopevl_val && *p_stopevl_val == (uint32_t)want_sl,
              "StopEV_Low ptr l=%u", l);
        *p_stopevl_val = 99u;
        CHECK(cineei_raw_stopev_low(pg_7eec) == (uint32_t)want_sl && *p_stopevl_val == (uint32_t)want_sl,
              "StopEV_Low raw l=%u", l);
    }
    for (uint32_t h = 0; h <= 25; h++) {
        uint32_t hc = (h >= 7u && h <= 19u) ? h : 13u;
        int want_sh = cineei_calc_stop_idx(LOG_CINE_EI, BASE_ISO_HIGH, hc, 0x14u, 0x0du);
        *p_log_val = LOG_CINE_EI;
        *p_exphigh_val = h;
        *p_stopevh_val = 0xffffffffu; /* stale on first switch 800 -> 3200 */
        CHECK(cineei_get_stopev_high(p_stopevh_val) == p_stopevh_val && *p_stopevh_val == (uint32_t)want_sh,
              "StopEV_High ptr h=%u", h);
        *p_stopevh_val = 0xffffffffu;
        CHECK(cineei_raw_stopev_high(pg_7eec) == (uint32_t)want_sh && *p_stopevh_val == (uint32_t)want_sh,
              "StopEV_High raw h=%u", h);
    }
    /* 6c. Off / Flex leaves StopEV untouched */
    *p_log_val = LOG_OFF;
    *p_stopevq_val = 0xffffffffu; *p_stopevl_val = 0xffffffffu; *p_stopevh_val = 0xffffffffu;
    CHECK(cineei_raw_stopev_quick(pg_7eec) == 0xffffffffu, "Off leaves StopEV_Quick");
    CHECK(cineei_raw_stopev_low(pg_7eec)   == 0xffffffffu, "Off leaves StopEV_Low");
    CHECK(cineei_raw_stopev_high(pg_7eec)  == 0xffffffffu, "Off leaves StopEV_High");

    /* 7. Exhaustive v4 Dual-Trampoline (PID 0x4029 + IPC 0x200d/0x15f) verification! */
    for (uint32_t mv = 0; mv <= 1; mv++) {
        for (uint32_t log_s = 0; log_s <= 3; log_s++) {
            for (uint32_t bsens = 0; bsens <= 2; bsens++) {
                for (uint32_t bi = 0; bi <= 1; bi++) {
                    for (uint32_t eq = 1; eq <= 19; eq += 6) {
                        for (uint32_t orig = 0; orig <= 26; orig += 5) {
                            cineei_wire_res_t r = cineei_resolve_v4(orig, mv, log_s, bsens, bi, eq);
                            if (mv == 0u || (log_s != 2u && log_s != 3u)) {
                                /* Still mode OR Off/Flex: NEVER lock ISO, ALWAYS clear stale BaseSens -> 0 (wire 2 Off)! */
                                CHECK(r.iso_step == orig && r.base_sens == 0u,
                                      "Pass-through failed mv=%u log=%u bsens=%u orig=%u -> (%u,%u)",
                                      mv, log_s, bsens, orig, r.iso_step, r.base_sens);
                            } else {
                                /* Movie Cine EI / Quick: ALWAYS matched (800,Low) or (3200,High), NEVER mismatched! */
                                uint32_t want_bs = (bsens == 1u || bsens == 2u) ? bsens :
                                    (log_s == 3u ? (bi == 1u ? 2u : 1u) : (eq >= 13u ? 2u : 1u));
                                uint32_t want_iso = (want_bs == 2u) ? 0x14u : 0x0eu;
                                CHECK(r.base_sens == want_bs && r.iso_step == want_iso,
                                      "Lock failed mv=%u log=%u bsens=%u bi=%u eq=%u -> (%u,%u)",
                                      mv, log_s, bsens, bi, eq, r.iso_step, r.base_sens);
                            }
                        }
                    }
                }
            }
        }
    }

    /* 8. CRITICAL 4K 24p HORIZONTAL-BANDING REGRESSION:
     *    Before v4, callers 0x338e7c0/0x33a5c34/0x33a7c28/0x33a9f48 sent Normal ISO=100 (step 0x05)
     *    into IPC 0x200d/0x15f while EI=3200..12800 -> MLUT ratio = (12800<<9)/100 = 65536 (+7.0 EV!!).
     *    In v4, ALL 6 callers go through 0x34efc24 -> locked to 800 (Low) or 3200 (High) ->
     *    MLUT ratio is strictly bounded in [0x80 (-2.0 EV) .. 0x800 (+2.0 EV)]! */
    uint32_t bad_ratio = cpapp_mlut_ratio(12800u, step_to_numeric_iso(0x05u));
    CHECK(bad_ratio == 65536u, "Repro unhooked MLUT ratio=%u (+7 EV banding!)", bad_ratio);
    cineei_wire_res_t fixed_h = cineei_resolve_v4(0x05u, 1u, LOG_CINE_EI_QUICK, 2u, 0u, 19u);
    uint32_t good_ratio_h = cpapp_mlut_ratio(12800u, step_to_numeric_iso(fixed_h.iso_step));
    CHECK(good_ratio_h == 0x800u, "Fixed High 12800/3200 MLUT ratio=0x%x (+2.0 EV max!)", good_ratio_h);
    cineei_wire_res_t fixed_l = cineei_resolve_v4(0x05u, 1u, LOG_CINE_EI, 1u, 0u, 7u);
    uint32_t good_ratio_l = cpapp_mlut_ratio(200u, step_to_numeric_iso(fixed_l.iso_step));
    CHECK(good_ratio_l == 0x80u, "Fixed Low 200/800 MLUT ratio=0x%x (-2.0 EV min!)", good_ratio_l);
    CHECK(cpapp_ei_lut_offset_q8(iso_step_to_wire(fixed_l.iso_step), 0x14u) == 0, "800@800 = 0 EV");
    CHECK(cpapp_ei_lut_offset_q8(iso_step_to_wire(fixed_h.iso_step), 0x1au) == 0, "3200@3200 = 0 EV");

    /* 9. Cine EI Focus Peaking Noise-Coring Fix (Wave 25 [P3-01] @ vdf_set_peaking 0x34e8118):
     *    PROVEN from appFw 0x59f9e90 + string_english*.uxc + 0x34e7f14..0x34e807c:
     *      UI 0=High -> wire_level=2 (most sensitive/grainy), UI 1=Mid -> wire_level=1, UI 2=Low -> wire_level=0 (least grain!).
     *      mag_key 0x00/0x0a = 1.0x (hw_val 0..2), 0x14 = 2.0x (3..5), 0x28 = 4.0x (6..8), 0x50 = 8.0x (9..11, soft-edge boost!).
     *    - Still mode, Log Off, Flex ISO, Peaking Off, or wire_level==0 (Low): 100% pass-through.
     *    - Movie Cine EI / Quick:
     *        * NEVER boosts mag_key (preserves orig_mag_key so 1x stays in hw_val 0..2, NEVER zoomed 6..11!).
     *        * Clean Low Base 800 (base_idx == 7 && ei_idx <= 7, native 800 or pulled 200/400/640):
     *          keeps FULL-STRENGTH peaking (wire_level == orig_wire_level)!
     *        * High Base 3200 (base_idx >= 13) OR pushed EI (ei_idx > base_idx):
     *          steps wire_level DOWN by 1 (High 2->Mid 1, Mid 1->Low 0). */
    static const uint8_t orig_mags[3] = { 0x00u, 0x0au, 0x28u };
    for (uint8_t disp = 0; disp <= 1; disp++) {
        for (uint8_t lvl = 0; lvl <= 2; lvl++) {
            for (uint32_t mi = 0; mi < 3; mi++) {
                uint8_t omag = orig_mags[mi];
                for (uint32_t mv = 0; mv <= 1; mv++) {
                    for (uint32_t ls = 0; ls <= 3; ls++) {
                        for (uint32_t bi = 0; bi <= 1; bi++) {
                            for (uint32_t eq = 1; eq <= 19; eq += 3) {
                                uint32_t el = (eq <= 13u) ? eq : 13u;
                                uint32_t eh = (eq >= 7u)  ? eq : 7u;
                                cineei_peaking_res_t pr = cineei_resolve_peaking_v4(
                                    disp, lvl, omag, mv, ls, bi, eq, el, eh);
                                CHECK(pr.mag_key == omag,
                                      "Peaking mag_key MUST NEVER be boosted (got 0x%x want 0x%x)", pr.mag_key, omag);
                                if (disp == 0u || lvl == 0u || mv == 0u || (ls != 2u && ls != 3u)) {
                                    CHECK(pr.wire_level == lvl && pr.mag_key == omag,
                                          "Peaking passthrough disp=%u mv=%u ls=%u lvl=%u", disp, mv, ls, lvl);
                                } else {
                                    uint32_t b_idx = (ls == 2u) ? ((eq >= 13u) ? 13u : 7u) : (bi ? 13u : 7u);
                                    uint32_t e_idx = (ls == 2u) ? eq : (bi ? eh : el);
                                    uint8_t want_lvl = (b_idx >= 13u || e_idx > b_idx) ? (uint8_t)(lvl - 1u) : lvl;
                                    CHECK(pr.wire_level == want_lvl,
                                          "Peaking CineEI ls=%u bi=%u e=%u b=%u lvl=%u mag=0x%x -> (lvl=%u,mag=0x%x) want %u",
                                          ls, bi, e_idx, b_idx, lvl, omag, pr.wire_level, pr.mag_key, want_lvl);
                                    if (b_idx == 7u && e_idx <= 7u) {
                                        CHECK(pr.wire_level == lvl, "P3-01: Clean Low Base 800 / pulled EI must keep full peaking!");
                                    } else {
                                        CHECK(pr.wire_level == (uint8_t)(lvl - 1u) && pr.wire_level <= 1u,
                                              "P3-01: High Base 3200 / pushed EI must step down by 1!");
                                    }
                                    if (omag == 0x00u || omag == 0x0au) {
                                        uint32_t hw_val = (uint32_t)pr.wire_level;
                                        CHECK(hw_val <= 2u, "1x Cine EI hw_val=%u must stay <= 2 (never zoomed 6..11)", hw_val);
                                    }
                                }
                            }
                        }
                    }
                }
            }
        }
    }
    /* Explicit P3-01 boundary spot checks: Low Base 800 pulled/native vs pushed vs High Base 3200 */
    {
        /* Manual Low Base 800 @ EI 400 (el=4) & EI 640 (el=6) & EI 800 (el=7): High(2) stays High(2), Mid(1) stays Mid(1) */
        CHECK(cineei_resolve_peaking_v4(1u, 2u, 0x00u, 1u, 3u, 0u, 7u, 4u, 13u).wire_level == 2u, "P3-01 EI 400 High stays High");
        CHECK(cineei_resolve_peaking_v4(1u, 2u, 0x00u, 1u, 3u, 0u, 7u, 6u, 13u).wire_level == 2u, "P3-01 EI 640 High stays High");
        CHECK(cineei_resolve_peaking_v4(1u, 2u, 0x00u, 1u, 3u, 0u, 7u, 7u, 13u).wire_level == 2u, "P3-01 EI 800 High stays High");
        CHECK(cineei_resolve_peaking_v4(1u, 1u, 0x00u, 1u, 3u, 0u, 7u, 7u, 13u).wire_level == 1u, "P3-01 EI 800 Mid stays Mid");
        /* Manual Low Base 800 pushed to EI 1000 (el=8): High(2)->Mid(1), Mid(1)->Low(0) */
        CHECK(cineei_resolve_peaking_v4(1u, 2u, 0x00u, 1u, 3u, 0u, 7u, 8u, 13u).wire_level == 1u, "P3-01 Low pushed EI 1000 High->Mid");
        CHECK(cineei_resolve_peaking_v4(1u, 1u, 0x00u, 1u, 3u, 0u, 7u, 8u, 13u).wire_level == 0u, "P3-01 Low pushed EI 1000 Mid->Low");
        /* Manual High Base 3200 @ EI 1600 (eh=10) & EI 3200 (eh=13) & EI 6400 (eh=16): High(2)->Mid(1), Mid(1)->Low(0) */
        CHECK(cineei_resolve_peaking_v4(1u, 2u, 0x00u, 1u, 3u, 1u, 13u, 7u, 10u).wire_level == 1u, "P3-01 High Base 3200 pulled High->Mid");
        CHECK(cineei_resolve_peaking_v4(1u, 2u, 0x00u, 1u, 3u, 1u, 13u, 7u, 13u).wire_level == 1u, "P3-01 High Base 3200 native High->Mid");
        CHECK(cineei_resolve_peaking_v4(1u, 1u, 0x00u, 1u, 3u, 1u, 13u, 7u, 16u).wire_level == 0u, "P3-01 High Base 3200 pushed Mid->Low");
        /* Cine EI Quick @ EI 800 (eq=7) keeps High(2); @ EI 1000 (eq=8) steps High(2)->Mid(1); @ EI 3200 (eq=13) steps High(2)->Mid(1) */
        CHECK(cineei_resolve_peaking_v4(1u, 2u, 0x00u, 1u, 2u, 0u, 7u,  7u, 13u).wire_level == 2u, "P3-01 Quick EI 800 High stays High");
        CHECK(cineei_resolve_peaking_v4(1u, 2u, 0x00u, 1u, 2u, 0u, 8u,  7u, 13u).wire_level == 1u, "P3-01 Quick EI 1000 High->Mid");
        CHECK(cineei_resolve_peaking_v4(1u, 2u, 0x00u, 1u, 2u, 0u, 13u, 7u, 13u).wire_level == 1u, "P3-01 Quick EI 3200 High->Mid");
    }

    if (fails == 0) {
        printf("ALL CINEEI_STUBS_V4 HOST UNIT TESTS PASSED (%d checks, 0 failures)!\n", checks);
        return 0;
    }
    printf("FAILED: %d/%d checks failed.\n", fails, checks);
    return 1;
}
