/*
 * cineei_stubs_v4.c — Pure, stateless, mode-aware Dual-CPU Cine EI (ISO 800 / 3200) appFw.so stubs
 * Target: Sony ILCE-7CM2 (a7C II, Ver. 2.01) appFw.so RX caves:
 *   Cave 1: 0x1656900..0x1656aff (512 B)
 *   Cave 2: 0x1657700..0x1657aff (1024 B; post-sleeper_pack free .rela.dyn RX cave, < 0x1657de0 .rela.plt)
 *
 * WAVE 4 DEEP AUDIT FIXES OVER v3 (100% binary-proven against unpacked Ver. 2.01 appFw.so + cpapp-b.bin):
 *   1. [CRITICAL — Direct 4K 24p Horizontal-Banding Amplifier] Single chokepoint hook at 0x34efc24
 *      inside 0x34efc10 (called by 0x34c8c18 IPC 0x200d/0x15f SET_ISO -> cpapp MLUT base_iso):
 *      - v3 only hooked 1 of 6 callers (0x344daf8); the other 5 callers (0x3104d3c, 0x338e7c0,
 *        0x33a5c34, 0x33a7c28, 0x33a9f48) sent Normal Movie ISO (100/160/200) into cpapp's
 *        ddl_VfxSetMlutEIGain ratio=(ei<<9)/base_iso -> +5 to +7 EV shadow amplification exposing
 *        IMX710 horizontal row-noise banding!
 *      - v4 locks ALL 6 callers at 0x34efc24 when MovieMode (0x2879804)!=0 && LogShooting in {2,3},
 *        with BaseSens==0 transition fallback to clamped BaseISO / EIQuick>=13.
 *   2. [HIGH — Still-Mode ISO Lock Prevention + Stale BaseSens Leak Fix] PID 0x4029 trampoline (0x352a678):
 *      - Checks BOTH [x29,#0x58] (MovieMode 0x2879804 != 0) AND [x29,#0x50] (LogShooting in {2,3}).
 *      - When Still mode OR Off/Flexible ISO: forces w21=0 (PID 0x4029 byte[0xe] = 2 Off) so stale
 *        BaseSens never leaks to cpapp, and keeps Still/Off/Flex ISO completely untouched.
 *      - When Movie Cine EI / Quick: if w21==0 during transition, derives w21 (1/2) from clamped
 *        BaseISO or EIQuick>=13 and locks wire ISO to matching 0x0e (800) / 0x14 (3200).
 *   3. [HIGH — Eliminate ALL 6 Direct-ADRP Raw .bss Bypasses] Property table 0x5584c10 q[4] getters
 *      used by HAITA (0x24cb320, ISO wheel 0x26a856c/0x26a8660) & property-sync (0x28bb0c8):
 *      - BaseISO (0x277541c), QuickThresh (0x2775458), EIQuick (0x2775494), ExpLow (0x27754d0),
 *        ExpHigh (0x277550c), HighBase (0x282ac6c) — ALL hooked after stock ADRP (zero ADRP in cave).
 *   4. [MEDIUM-HIGH — Clamp EI_Active (prop 0x1e02)] Pointer getter (0x288e388) & raw getter (0x282a8c4):
 *      - Clamps outside [1..19] (ISO 200..12800) -> (BaseSens==2 ? 13 : 7), preventing dirty v2 NVRAM
 *        0x19 (ISO 51200) from leaking on boot into PID 0x4029 byte[0xf] or SET_EIGAIN.
 *   5. [MEDIUM — Live-Sync StopEV_1e0e / StopEV_Low / StopEV_High] Pointer & raw getters:
 *      - SetBaseISO (0x26a7f2c) never recomputed StopEV_Low/High; v4 syncs exact 0x253ba24 formula
 *        on read so HUD +/- X.XE updates immediately on every Base ISO toggle and boot.
 *   6. Retains ALL verified v3 fixes (mode-aware Base ISO/EI inhibits, native LogShooting inhibit
 *      preservation, inline ISO 3200 fixes, ExpHigh rows 1..13, real HAITA[0x0585] @ 0x4b2be98).
 *
 * ZERO mutable globals (.data = 0, .bss = 0, .rodata = 0), 0 ADRP, 100% ASLR-safe.
 */

typedef unsigned char      u8;
typedef unsigned short     u16;
typedef unsigned int       u32;
typedef unsigned long long u64;

typedef u16 __attribute__((aligned(1))) ua_u16;
typedef u32 __attribute__((aligned(1))) ua_u32;
typedef u64 __attribute__((aligned(1))) ua_u64;

/* Verified compile-time byte deltas inside appFw.so static .bss struct (base 0x7e504d8) */
#define OFF_LOG_VAL_TO_LOG_INH       0x001cu  /* 0x1dfbc - 0x1dfa0 */
#define OFF_BASEISO_VAL_TO_LOG_VAL   0x1a78u  /* 0x1fa18 - 0x1dfa0 */
#define OFF_BASEISO_ST_TO_LOG_VAL    0x1a80u  /* 0x1fa20 - 0x1dfa0 */
#define OFF_EIQUICK_ST_TO_LOG_VAL    0x1ad8u  /* 0x1fa78 - 0x1dfa0 */
#define OFF_EXPLOW_ST_TO_LOG_VAL     0x1b10u  /* 0x1fab0 - 0x1dfa0 */
#define OFF_EXPLOW_ST_TO_BASE_VAL    0x0098u  /* 0x1fab0 - 0x1fa18 */
#define OFF_EXPHIGH_ST_TO_LOG_VAL    0x1b48u  /* 0x1fae8 - 0x1dfa0 */
#define OFF_EXPHIGH_ST_TO_BASE_VAL   0x00d0u  /* 0x1fae8 - 0x1fa18 */
#define OFF_EIACTIVE_TO_BASESENS     0x0080u  /* 0x9bb00 - 0x9ba80 */
#define OFF_STOPEVQ_TO_LOG_VAL       0x7dd50u /* 0x9bcf0 - 0x1dfa0 (Low=+0x30, High=+0x60) */
#define OFF_STOPEVQ_TO_EIQUICK_VAL   0x7c280u /* 0x9bcf0 - 0x1fa70 (Low=-0x08, High=-0x10) */

/* Page-relative offsets for property table 0x5584c38 direct-ADRP getters:
 *   +0x28 (.act, dispatched by 0x28bb0e4) AND +0x20 (.set, dispatched by 0x28bb0c8 / HAITA) */
#define PG_OFF_BASEISO_VAL           0xef0u   /* 0x7e6f000 + 0xef0 (.act) */
#define PG_OFF_BASEISO_SET           0xef8u   /* 0x7e6f000 + 0xef8 (.set) */
#define PG_OFF_QUICKTHRESH_VAL       0xf10u   /* 0x7e6f000 + 0xf10 (.act) */
#define PG_OFF_QUICKTHRESH_SET       0xf18u   /* 0x7e6f000 + 0xf18 (.set) */
#define PG_OFF_EIQUICK_VAL           0xf48u   /* 0x7e6f000 + 0xf48 (.act) */
#define PG_OFF_EIQUICK_SET           0xf50u   /* 0x7e6f000 + 0xf50 (.set) */
#define PG_OFF_EXPLOW_VAL            0xf80u   /* 0x7e6f000 + 0xf80 (.act) */
#define PG_OFF_EXPLOW_SET            0xf88u   /* 0x7e6f000 + 0xf88 (.set) */
#define PG_OFF_EXPHIGH_VAL           0xfb8u   /* 0x7e6f000 + 0xfb8 (.act) */
#define PG_OFF_EXPHIGH_SET           0xfc0u   /* 0x7e6f000 + 0xfc0 (.set) */
#define PG_OFF_EIACTIVE_VAL          0xf58u   /* 0x7eeb000 + 0xf58 (.act & .set) */
#define PG_OFF_HIGHBASE_VAL          0xf90u   /* 0x7eeb000 + 0xf90 (.act & .set) */
#define PG_OFF_STOPEVQ_VAL           0x1c8u   /* 0x7eec000 + 0x1c8 (.act & .set) */
#define PG_OFF_STOPEVL_VAL           0x1f8u   /* 0x7eec000 + 0x1f8 (.act & .set) */
#define PG_OFF_STOPEVH_VAL           0x228u   /* 0x7eec000 + 0x228 (.act & .set) */

/* ============================================================================
 * Compact shared noinline cores (eliminates duplicate clamp/StopEV code!)
 * ============================================================================ */
#if !defined(HOST_TEST) && !defined(__APPLE__)
__attribute__((noinline, section(".text.c2_core_stopev")))
#else
__attribute__((noinline))
#endif
static u32 sync_stopev_val_core(u32 *p, u32 idx) {
    /* idx: 0 = StopEV_1e0e (Quick), 1 = StopEV_Low (1e0f), 2 = StopEV_High (1e10) */
    const u8 *b = (const u8 *)p;
    u32 want_log = (idx == 0u) ? 2u : 3u;
    u32 log_off  = OFF_STOPEVQ_TO_LOG_VAL + idx * 0x30u;
    if (*(const volatile u32 *)(b - log_off) != want_log) {
        return *(volatile u32 *)p;
    }
    u32 src_off = OFF_STOPEVQ_TO_EIQUICK_VAL - idx * 8u;
    u32 v       = *(const volatile u32 *)(b - src_off);
    u32 lo      = (idx == 2u) ? 7u  : 1u;
    u32 span    = (idx == 0u) ? 18u : 12u;
    if ((v - lo) > span) {
        v = (idx == 2u) ? 13u : 7u;
    }
    u32 sub_v = (idx == 2u || (idx == 0u && v >= 13u)) ? 7u : 1u;
    u32 s = v - sub_v;
    *(volatile u32 *)p = s;
    return s;
}

#if !defined(HOST_TEST) && !defined(__APPLE__)
__attribute__((noinline, section(".text.c2_core_stopev")))
#else
__attribute__((noinline))
#endif
static u32 *sync_stopev_ptr_core(u32 *p, u32 idx) {
    (void)sync_stopev_val_core(p, idx);
    return p;
}

/* ============================================================================
 * CAVE 1 (0x1656900..0x1656aff, 512 B): Core pointer & inhibit getter stubs
 * ============================================================================ */
#if !defined(HOST_TEST) && !defined(__APPLE__)
__attribute__((section(".text.c1_highbase")))
#endif
u32 *cineei_set_highbase_3200(u32 *p) {
    *(volatile u32 *)p = 0x14u;
    return p;
}

#if !defined(HOST_TEST) && !defined(__APPLE__)
__attribute__((section(".text.c1_thresh")))
#endif
u32 *cineei_set_quick_thresh(u32 *p) {
    *(volatile u32 *)p = 0x0du;
    return p;
}

#if !defined(HOST_TEST) && !defined(__APPLE__)
__attribute__((section(".text.c1_logshoot")))
#endif
u8 *cineei_clr_log_shooting(u8 *st) {
    u8 flex_inh = *(volatile u8 *)(st + 0x16);
    *(volatile u8 *)(st + 0x17) = flex_inh;
    *(volatile u8 *)(st + 0x18) = flex_inh;
    return st;
}

#if !defined(HOST_TEST) && !defined(__APPLE__)
__attribute__((section(".text.c1_baseiso_val")))
#endif
u32 *cineei_get_base_iso(u32 *p) {
    u32 v = *(volatile u32 *)p;
    if (v >= 2u && *(const volatile u32 *)((const u8 *)p - OFF_BASEISO_VAL_TO_LOG_VAL) == 3u) {
        *(volatile u32 *)p = 0u;
    }
    return p;
}

#if !defined(HOST_TEST) && !defined(__APPLE__)
__attribute__((section(".text.c1_baseiso")))
#endif
u8 *cineei_clr_base_iso(u8 *st) {
    const u8 *lp = st - OFF_BASEISO_ST_TO_LOG_VAL;
    u32 log_mode = *(const volatile u32 *)lp;
    u8  log_inh  = *(const volatile u8  *)(lp + OFF_LOG_VAL_TO_LOG_INH);
    *(volatile u32 *)(st + 0x14) = (log_mode == 3u && log_inh == 0u) ? 0x01000000u : 0x01000001u;
    return st;
}

#if !defined(HOST_TEST) && !defined(__APPLE__)
__attribute__((section(".text.c1_eiquick_val")))
#endif
u32 *cineei_get_ei_quick(u32 *p) {
    if ((*(volatile u32 *)p - 1u) > 18u) *(volatile u32 *)p = 7u;
    return p;
}

#if !defined(HOST_TEST) && !defined(__APPLE__)
__attribute__((section(".text.c1_eilow_val")))
#endif
u32 *cineei_get_exp_low(u32 *p) {
    if ((*(volatile u32 *)p - 1u) > 12u) *(volatile u32 *)p = 7u;
    return p;
}

#if !defined(HOST_TEST) && !defined(__APPLE__)
__attribute__((section(".text.c1_eihigh_val")))
#endif
u32 *cineei_get_exp_high(u32 *p) {
    if ((*(volatile u32 *)p - 7u) > 12u) *(volatile u32 *)p = 13u;
    return p;
}

#if !defined(HOST_TEST) && !defined(__APPLE__)
__attribute__((section(".text.c1_eiactive_val")))
#endif
u32 *cineei_get_ei_active(u32 *p) {
    if ((*(volatile u32 *)p - 1u) > 18u) {
        u32 bs = *(const volatile u32 *)((const u8 *)p + OFF_EIACTIVE_TO_BASESENS);
        *(volatile u32 *)p = (bs == 2u) ? 13u : 7u;
    }
    return p;
}

#if !defined(HOST_TEST) && !defined(__APPLE__)
__attribute__((section(".text.c1_eiquick")))
#endif
u8 *cineei_mask_ei_quick(u8 *st) {
    const u8 *lp = st - OFF_EIQUICK_ST_TO_LOG_VAL;
    u32 log_mode = *(const volatile u32 *)lp;
    u8  log_inh  = *(const volatile u8  *)(lp + OFF_LOG_VAL_TO_LOG_INH);
    *(volatile u8 *)(st + 0x14) = (u8)!(log_mode == 2u && log_inh == 0u);
    *(volatile ua_u64 *)(st + 0x15) = 1ull;
    *(volatile ua_u64 *)(st + 0x1d) = 0ull;
    *(volatile ua_u32 *)(st + 0x25) = 0u;
    *(volatile ua_u32 *)(st + 0x29) = 0x01010101u;
    *(volatile ua_u16 *)(st + 0x2d) = 0x0101u;
    return st;
}

#if !defined(HOST_TEST) && !defined(__APPLE__)
__attribute__((section(".text.c1_eilow")))
#endif
u8 *cineei_mask_exp_low(u8 *st) {
    const u8 *lp = st - OFF_EXPLOW_ST_TO_LOG_VAL;
    u32 log_mode = *(const volatile u32 *)lp;
    u8  log_inh  = *(const volatile u8  *)(lp + OFF_LOG_VAL_TO_LOG_INH);
    u32 base_iso = *(const volatile u32 *)(st - OFF_EXPLOW_ST_TO_BASE_VAL);
    *(volatile u8 *)(st + 0x14) = (u8)!(log_mode == 3u && log_inh == 0u && base_iso != 1u);
    *(volatile ua_u64 *)(st + 0x15) = 1ull;
    *(volatile ua_u64 *)(st + 0x1b) = 0ull;
    return st;
}

#if !defined(HOST_TEST) && !defined(__APPLE__)
__attribute__((section(".text.c1_eihigh")))
#endif
u8 *cineei_mask_exp_high(u8 *st) {
    const u8 *lp = st - OFF_EXPHIGH_ST_TO_LOG_VAL;
    u32 log_mode = *(const volatile u32 *)lp;
    u8  log_inh  = *(const volatile u8  *)(lp + OFF_LOG_VAL_TO_LOG_INH);
    u32 base_iso = *(const volatile u32 *)(st - OFF_EXPHIGH_ST_TO_BASE_VAL);
    *(volatile u8 *)(st + 0x14) = (u8)!(log_mode == 3u && log_inh == 0u && base_iso == 1u);
    *(volatile ua_u64 *)(st + 0x1b) = 1ull;
    *(volatile ua_u64 *)(st + 0x21) = 0ull;
    *(volatile ua_u32 *)(st + 0x29) = 0x01010101u;
    *(volatile ua_u16 *)(st + 0x2d) = 0x0101u;
    return st;
}

/* ============================================================================
 * CAVE 2 (0x1657700..0x16579ff, 768 B): StopEV sync + Raw q[4] getters (+ tramp2)
 * ============================================================================ */
#if !defined(HOST_TEST) && !defined(__APPLE__)
__attribute__((section(".text.c2_stopevq_val")))
#endif
u32 *cineei_get_stopev_quick(u32 *p) { return sync_stopev_ptr_core(p, 0u); }

#if !defined(HOST_TEST) && !defined(__APPLE__)
__attribute__((section(".text.c2_stopevl_val")))
#endif
u32 *cineei_get_stopev_low(u32 *p)   { return sync_stopev_ptr_core(p, 1u); }

#if !defined(HOST_TEST) && !defined(__APPLE__)
__attribute__((section(".text.c2_stopevh_val")))
#endif
u32 *cineei_get_stopev_high(u32 *p)  { return sync_stopev_ptr_core(p, 2u); }

/* Direct-ADRP property table 0x5584c10 q[4] hooks (x0 = page base from stock ADRP!) */
#if !defined(HOST_TEST) && !defined(__APPLE__)
__attribute__((section(".text.c2_raw_baseiso")))
#endif
u32 cineei_raw_base_iso(u8 *page) {
    return *(volatile u32 *)cineei_get_base_iso((u32 *)(page + PG_OFF_BASEISO_VAL));
}

#if !defined(HOST_TEST) && !defined(__APPLE__)
__attribute__((section(".text.c2_raw_thresh")))
#endif
u32 cineei_raw_quick_thresh(u8 *page) {
    *(volatile u32 *)(page + PG_OFF_QUICKTHRESH_VAL) = 0x0du;
    return 0x0du;
}

#if !defined(HOST_TEST) && !defined(__APPLE__)
__attribute__((section(".text.c2_raw_eiquick")))
#endif
u32 cineei_raw_ei_quick(u8 *page) {
    return *(volatile u32 *)cineei_get_ei_quick((u32 *)(page + PG_OFF_EIQUICK_VAL));
}

#if !defined(HOST_TEST) && !defined(__APPLE__)
__attribute__((section(".text.c2_raw_explow")))
#endif
u32 cineei_raw_exp_low(u8 *page) {
    return *(volatile u32 *)cineei_get_exp_low((u32 *)(page + PG_OFF_EXPLOW_VAL));
}

#if !defined(HOST_TEST) && !defined(__APPLE__)
__attribute__((section(".text.c2_raw_exphigh")))
#endif
u32 cineei_raw_exp_high(u8 *page) {
    return *(volatile u32 *)cineei_get_exp_high((u32 *)(page + PG_OFF_EXPHIGH_VAL));
}

#if !defined(HOST_TEST) && !defined(__APPLE__)
__attribute__((section(".text.c2_raw_eiactive")))
#endif
u32 cineei_raw_ei_active(u8 *page) {
    return *(volatile u32 *)cineei_get_ei_active((u32 *)(page + PG_OFF_EIACTIVE_VAL));
}

#if !defined(HOST_TEST) && !defined(__APPLE__)
__attribute__((section(".text.c2_raw_highbase")))
#endif
u32 cineei_raw_highbase(u8 *page) {
    *(volatile u32 *)(page + PG_OFF_HIGHBASE_VAL) = 0x14u;
    return 0x14u;
}

#if !defined(HOST_TEST) && !defined(__APPLE__)
__attribute__((section(".text.c2_raw_stopevq")))
#endif
u32 cineei_raw_stopev_quick(u8 *page) { return sync_stopev_val_core((u32 *)(page + PG_OFF_STOPEVQ_VAL), 0u); }

#if !defined(HOST_TEST) && !defined(__APPLE__)
__attribute__((section(".text.c2_raw_stopevl")))
#endif
u32 cineei_raw_stopev_low(u8 *page)   { return sync_stopev_val_core((u32 *)(page + PG_OFF_STOPEVL_VAL), 1u); }

#if !defined(HOST_TEST) && !defined(__APPLE__)
__attribute__((section(".text.c2_raw_stopevh")))
#endif
u32 cineei_raw_stopev_high(u8 *page)  { return sync_stopev_val_core((u32 *)(page + PG_OFF_STOPEVH_VAL), 2u); }

/* Direct-ADRP property table 0x5584c38 +0x20 (.set) hooks for Group A (page 0x7e6f000; HAITA 0x28bb0c8) */
#if !defined(HOST_TEST) && !defined(__APPLE__)
__attribute__((section(".text.c2_set_baseiso")))
#endif
u32 cineei_set_raw_base_iso(u8 *page) {
    u32 *p = (u32 *)(page + PG_OFF_BASEISO_SET);
    u32 v = *(volatile u32 *)p;
    if (v >= 2u) {
        const u8 *log_p = (const u8 *)p - OFF_BASEISO_ST_TO_LOG_VAL; /* 0x7e6e478 (.act) / +8 (.set) */
        if (*(const volatile u32 *)log_p == 3u || *(const volatile u32 *)(log_p + 8u) == 3u) {
            *(volatile u32 *)p = 0u;
            return 0u;
        }
    }
    return v;
}

#if !defined(HOST_TEST) && !defined(__APPLE__)
__attribute__((section(".text.c2_set_thresh")))
#endif
u32 cineei_set_raw_quick_thresh(u8 *page) {
    *(volatile u32 *)(page + PG_OFF_QUICKTHRESH_SET) = 0x0du;
    return 0x0du;
}

#if !defined(HOST_TEST) && !defined(__APPLE__)
__attribute__((section(".text.c2_set_eiquick")))
#endif
u32 cineei_set_raw_ei_quick(u8 *page) {
    return *(volatile u32 *)cineei_get_ei_quick((u32 *)(page + PG_OFF_EIQUICK_SET));
}

#if !defined(HOST_TEST) && !defined(__APPLE__)
__attribute__((section(".text.c2_set_explow")))
#endif
u32 cineei_set_raw_exp_low(u8 *page) {
    return *(volatile u32 *)cineei_get_exp_low((u32 *)(page + PG_OFF_EXPLOW_SET));
}

#if !defined(HOST_TEST) && !defined(__APPLE__)
__attribute__((section(".text.c2_set_exphigh")))
#endif
u32 cineei_set_raw_exp_high(u8 *page) {
    return *(volatile u32 *)cineei_get_exp_high((u32 *)(page + PG_OFF_EXPHIGH_SET));
}

/* Pure functional core matching BOTH v4 ARM64 wire-ISO trampolines (0x352a678 & 0x34efc24) */
#ifdef HOST_TEST
typedef struct {
    u32 iso_step;
    u32 base_sens; /* 0=Off (wire 2), 1=Low (wire 0), 2=High (wire 1) */
} cineei_wire_res_t;

cineei_wire_res_t cineei_resolve_v4(
    u32 orig_iso, u32 movie_mode, u32 log_shooting, u32 base_sens,
    u32 base_iso_clamped, u32 ei_quick_clamped
) {
    cineei_wire_res_t r;
    if (movie_mode == 0u || (log_shooting != 2u && log_shooting != 3u)) {
        r.iso_step = orig_iso;
        r.base_sens = 0u; /* Force wire BaseSens = 2 (Off) in Still / Off / Flex! */
        return r;
    }
    u32 bs = base_sens;
    if (bs != 1u && bs != 2u) {
        if (log_shooting == 3u) {
            bs = (base_iso_clamped == 1u) ? 2u : 1u;
        } else {
            bs = (ei_quick_clamped >= 13u) ? 2u : 1u;
        }
    }
    r.base_sens = bs;
    r.iso_step = (bs == 2u) ? 0x14u : 0x0eu;
    return r;
}

typedef struct {
    u8 wire_level; /* [x29, #0x5a]: 0=Low, 1=Mid, 2=High (PROVEN: appFw 0x34e7f14 flips UI 0=High/1=Mid/2=Low -> wire 2/1/0!) */
    u8 mag_key;    /* [x29, #0x5b]: 0x00/0x0a=1x (hw 0..2), 0x14=2x (hw 3..5), 0x28=4x (hw 6..8), 0x50=8x (hw 9..11) */
} cineei_peaking_res_t;

/* Pure functional core matching v4 Wave 25 [P3-01] ARM64 peaking trampoline tramp3 (vdf_set_peaking @ 0x34e8118):
 *   - NEVER boosts mag_key (keeps 1x in 0x00/0x0a -> hw_val 0..2 instead of zoomed 4x/8x soft-edge-boost presets 6..11!).
 *   - Keeps full-strength Focus Peaking (nl = orig_wire_level) at clean Low Base ISO 800 with EI <= 800
 *     (base_idx == 7u && ei_idx <= 7u), stepping down by 1 (High 2->Mid 1, Mid 1->Low 0) ONLY at
 *     High Base ISO 3200 (base_idx >= 13u) or pushed EI (ei_idx > base_idx)! */
cineei_peaking_res_t cineei_resolve_peaking_v4(
    u8 peaking_disp, u8 orig_wire_level, u8 orig_mag_key,
    u32 movie_mode, u32 log_shooting,
    u32 base_iso_clamped, u32 ei_quick_clamped, u32 exp_low_clamped, u32 exp_high_clamped
) {
    cineei_peaking_res_t r;
    r.wire_level = orig_wire_level;
    r.mag_key    = orig_mag_key;
    if (peaking_disp == 0u || orig_wire_level == 0u || movie_mode == 0u || (log_shooting != 2u && log_shooting != 3u)) {
        return r;
    }
    u32 base_idx, ei_idx;
    if (log_shooting == 2u) {
        ei_idx   = ei_quick_clamped;
        base_idx = (ei_idx >= 13u) ? 13u : 7u;
    } else {
        if (base_iso_clamped != 0u) {
            base_idx = 13u;
            ei_idx   = exp_high_clamped;
        } else {
            base_idx = 7u;
            ei_idx   = exp_low_clamped;
        }
    }
    /* Wave 25 [P3-01]: Keep full peaking at clean Low Base 800 (base_idx==7 && ei_idx<=7);
     * step down -1 ONLY at High Base 3200 (base_idx>=13) or pushed EI (ei_idx > base_idx). */
    u32 nl = (u32)orig_wire_level;
    if (base_idx >= 13u || ei_idx > base_idx) {
        nl = (u32)orig_wire_level - 1u;
    }
    r.wire_level = (u8)nl;
    return r;
}
#endif
