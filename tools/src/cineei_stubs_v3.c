/*
 * cineei_stubs_v3.c — Pure, stateless, mode-aware Dual-CPU Cine EI (ISO 800 / 3200) appFw.so stubs
 * Target: Sony ILCE-7CM2 (a7C II, Ver. 2.01) appFw.so RX code cave (0x1656900..0x1656aff)
 *
 * v3 FIXES ALL LIVE-CAMERA MAIN 1 BASE ISO + EXPOSURE INDEX + MANUAL CINE EI BUGS:
 *   1. Mode-aware Base ISO inhibit (cineei_clr_base_iso @ 0x2868f90):
 *      - v1/v2 unconditionally set BaseISO_st[0x14]=0 even in Cine EI Quick (LogShooting==2)!
 *      - In Cine EI Quick, Main 1 [19] Base ISO (0x1b5fb68) displays EIQuick>=QuickThresh and
 *        ignores BaseISO_val, yet clicking Base ISO opened screen 0xd4 and called 0x26a7f2c(1),
 *        mutating BaseSens=2 (ISO 3200) + EI_Active=*ExpHigh (factory NVRAM 0x19 = ISO 51200 ->
 *        +6.0 EV overexposed + mad grain!) without changing the Main 1 Base ISO readout.
 *      - v3 reads LogShooting_val (st - 0x1a80) and LogShooting_st[0x14] (st - 0x1a64) via fixed
 *        ASLR-safe offsets within appFw.so's static .bss struct (0x7e504d8): Base ISO is enabled
 *        (st[0x14]=0) ONLY in manual Cine EI (LogShooting==3) when Log Shooting is not inhibited
 *        (not Still mode, not Movie Recording); otherwise globally inhibited (st[0x14]=1), matching
 *        native Sony FX3/FX2 behavior across Main 1 [19], Exposure menu, and Base ISO Switch key!
 *   2. Mode-aware EI inhibits (EIQuick @ 0x2868fe0, ExpLow @ 0x2869008, ExpHigh @ 0x2869030) and
 *      native LogShooting inhibit preservation (0x2867280 mirrors Flexible ISO st[0x16] -> st[0x17..18]
 *      without smashing Still/Recording global inhibit st[0x14]).
 *   3. Factory NVRAM value clamps on getters (0x2868f7c, 0x2868fcc, 0x2868ff4, 0x286901c):
 *      - BaseISO (BKID 0x02cf1023 factory = 0x02 '-'): snaps >=2 -> 0 (ISO 800) in LogShooting==3
 *        so Main 1 [20] ISO/EI (0x1b65a8c) never hits fatal assert.
 *      - EIQuick (BKID 0x02cf1027 factory = 0x19 = ISO 51200): clamps outside [1..19] -> 7 (ISO 800).
 *      - ExpLow  (prop 0x642): clamps outside [1..13] -> 7 (ISO 800).
 *      - ExpHigh (BKID 0x02cf102b factory = 0x19 = ISO 51200): clamps outside [7..19] -> 13 (ISO 3200,
 *        0.00 EV), eliminating +4 EV first-switch overexposure/grain even in manual Cine EI!
 *   4. Keeps both verified wire-ISO lock trampolines (0x352a678 PID 0x4029 & 0x344daf8 IPC 0x200d/0x15f).
 *   5. In build_cineei_v3.py: fixes ExpHigh (MID 0x1b7) visible rows range(7,20) -> range(1,14)
 *      (enum 7..19 = ISO 800..12800) and patches real HAITA[0x0585] (0x4b2be98) instead of
 *      unrelated HAITA[0x0654] (FACE_DETECTION_IN_MULTI).
 *
 * ZERO mutable globals (.data = 0, .bss = 0, .rodata = 0), 100% ASLR-safe.
 */

typedef unsigned char      u8;
typedef unsigned short     u16;
typedef unsigned int       u32;
typedef unsigned long long u64;

typedef u16 __attribute__((aligned(1))) ua_u16;
typedef u32 __attribute__((aligned(1))) ua_u32;
typedef u64 __attribute__((aligned(1))) ua_u64;

/* Verified compile-time byte deltas inside appFw.so static .bss struct (base 0x7e504d8):
 *   LogShooting_val (0x286725c): +0x1dfa0    LogShooting_st (0x2867270): +0x1dfa8 (+0x14 inh = +0x1dfbc)
 *   BaseISO_val     (0x2868f6c): +0x1fa18    BaseISO_st     (0x2868f80): +0x1fa20
 *   EIQuick_val     (0x2868fbc): +0x1fa70    EIQuick_st     (0x2868fd0): +0x1fa78
 *   ExpLow_val      (0x2868fe4): +0x1faa8    ExpLow_st      (0x2868ff8): +0x1fab0
 *   ExpHigh_val     (0x286900c): +0x1fae0    ExpHigh_st     (0x2869020): +0x1fae8
 */
#define OFF_LOG_VAL_TO_LOG_INH      0x001cu  /* 0x1dfbc - 0x1dfa0 (LogShooting_st + 0x14) */
#define OFF_BASEISO_VAL_TO_LOG_VAL  0x1a78u  /* 0x1fa18 - 0x1dfa0 */
#define OFF_BASEISO_ST_TO_LOG_VAL   0x1a80u  /* 0x1fa20 - 0x1dfa0 */
#define OFF_EIQUICK_ST_TO_LOG_VAL   0x1ad8u  /* 0x1fa78 - 0x1dfa0 */
#define OFF_EXPLOW_ST_TO_LOG_VAL    0x1b10u  /* 0x1fab0 - 0x1dfa0 */
#define OFF_EXPLOW_ST_TO_BASE_VAL   0x0098u  /* 0x1fab0 - 0x1fa18 */
#define OFF_EXPHIGH_ST_TO_LOG_VAL   0x1b48u  /* 0x1fae8 - 0x1dfa0 */
#define OFF_EXPHIGH_ST_TO_BASE_VAL  0x00d0u  /* 0x1fae8 - 0x1fa18 */

#if !defined(HOST_TEST) && !defined(__APPLE__)
__attribute__((section(".text.ce_highbase")))
#endif
u32 *cineei_set_highbase_3200(u32 *p) {
    *(volatile u32 *)p = 0x14u; /* ISO 3200 step */
    return p;
}

#if !defined(HOST_TEST) && !defined(__APPLE__)
__attribute__((section(".text.ce_thresh")))
#endif
u32 *cineei_set_quick_thresh(u32 *p) {
    *(volatile u32 *)p = 0x0du; /* ei_enum 13 = ISO 3200 */
    return p;
}

#if !defined(HOST_TEST) && !defined(__APPLE__)
__attribute__((section(".text.ce_logshoot")))
#endif
u8 *cineei_clr_log_shooting(u8 *st) {
    /* Preserve Sony's native st[0x14] (Still / Recording global inhibit), st[0x15] (Off),
     * and st[0x16] (Flexible ISO); mirror Flexible ISO availability to Cine EI Quick & Cine EI. */
    u8 flex_inh = *(volatile u8 *)(st + 0x16);
    *(volatile u8 *)(st + 0x17) = flex_inh; /* Cine EI Quick (val = 2) */
    *(volatile u8 *)(st + 0x18) = flex_inh; /* Cine EI       (val = 3) */
    return st;
}

#if !defined(HOST_TEST) && !defined(__APPLE__)
__attribute__((section(".text.ce_baseiso_val")))
#endif
u32 *cineei_get_base_iso(u32 *p) {
    u32 v = *(volatile u32 *)p;
    if (v >= 2u) {
        u32 log_mode = *(volatile u32 *)((u8 *)p - OFF_BASEISO_VAL_TO_LOG_VAL);
        if (log_mode == 3u) {
            *(volatile u32 *)p = 0u; /* Never leave '-' (2) in manual Cine EI (prevents 0x1b65a8c assert) */
        }
    }
    return p;
}

#if !defined(HOST_TEST) && !defined(__APPLE__)
__attribute__((section(".text.ce_baseiso")))
#endif
u8 *cineei_clr_base_iso(u8 *st) {
    const u8 *lp = st - OFF_BASEISO_ST_TO_LOG_VAL;
    u32 log_mode = *(const volatile u32 *)lp;
    u8  log_inh  = *(const volatile u8  *)(lp + OFF_LOG_VAL_TO_LOG_INH);
    /* Enable Base ISO (st[0x14]=0) ONLY in manual Cine EI (3) when Log Shooting is active/not inhibited.
     * In Cine EI Quick (2), Off (0), Flex (1), Still mode, or Recording: st[0x14]=1 (globally inhibited). */
    *(volatile u32 *)(st + 0x14) = (log_mode == 3u && log_inh == 0u) ? 0x01000000u : 0x01000001u;
    return st;
}

#if !defined(HOST_TEST) && !defined(__APPLE__)
__attribute__((section(".text.ce_eiquick_val")))
#endif
u32 *cineei_get_ei_quick(u32 *p) {
    u32 v = *(volatile u32 *)p;
    if ((v - 1u) > 18u) { /* outside [1..19] (ISO 200..12800), e.g. factory NVRAM 0x19 (ISO 51200) */
        *(volatile u32 *)p = 7u; /* ISO 800 (0.0E) */
    }
    return p;
}

#if !defined(HOST_TEST) && !defined(__APPLE__)
__attribute__((section(".text.ce_eilow_val")))
#endif
u32 *cineei_get_exp_low(u32 *p) {
    u32 v = *(volatile u32 *)p;
    if ((v - 1u) > 12u) { /* outside [1..13] (ISO 200..3200) */
        *(volatile u32 *)p = 7u; /* ISO 800 (0.0E) */
    }
    return p;
}

#if !defined(HOST_TEST) && !defined(__APPLE__)
__attribute__((section(".text.ce_eihigh_val")))
#endif
u32 *cineei_get_exp_high(u32 *p) {
    u32 v = *(volatile u32 *)p;
    if ((v - 7u) > 12u) { /* outside [7..19] (ISO 800..12800), e.g. factory NVRAM 0x19 (ISO 51200) */
        *(volatile u32 *)p = 13u; /* ISO 3200 (0.0E) */
    }
    return p;
}

#if !defined(HOST_TEST) && !defined(__APPLE__)
__attribute__((section(".text.ce_eiquick")))
#endif
u8 *cineei_mask_ei_quick(u8 *st) {
    const u8 *lp = st - OFF_EIQUICK_ST_TO_LOG_VAL;
    u32 log_mode = *(const volatile u32 *)lp;
    u8  log_inh  = *(const volatile u8  *)(lp + OFF_LOG_VAL_TO_LOG_INH);
    *(volatile u8 *)(st + 0x14) = (u8)!(log_mode == 2u && log_inh == 0u);
    /* ei_enum 0 (ISO 160) = 1; ISO 200..12800 (bytes 0x16..0x28, 19 B) = 0 */
    *(volatile ua_u64 *)(st + 0x15) = 1ull;
    *(volatile ua_u64 *)(st + 0x1d) = 0ull;
    *(volatile ua_u32 *)(st + 0x25) = 0u;
    /* ISO 16000..51200 (bytes 0x29..0x2e, 6 B) = 1 */
    *(volatile ua_u32 *)(st + 0x29) = 0x01010101u;
    *(volatile ua_u16 *)(st + 0x2d) = 0x0101u;
    return st;
}

#if !defined(HOST_TEST) && !defined(__APPLE__)
__attribute__((section(".text.ce_eilow")))
#endif
u8 *cineei_mask_exp_low(u8 *st) {
    const u8 *lp = st - OFF_EXPLOW_ST_TO_LOG_VAL;
    u32 log_mode = *(const volatile u32 *)lp;
    u8  log_inh  = *(const volatile u8  *)(lp + OFF_LOG_VAL_TO_LOG_INH);
    u32 base_iso = *(const volatile u32 *)(st - OFF_EXPLOW_ST_TO_BASE_VAL);
    /* Treat factory '-' (>=2) same as Low (0), matching cineei_get_base_iso clamp */
    *(volatile u8 *)(st + 0x14) = (u8)!(log_mode == 3u && log_inh == 0u && base_iso != 1u);
    /* ei_enum 0 (ISO 160) = 1; ISO 200..3200 (bytes 0x16..0x22, 13 B) = 0 */
    *(volatile ua_u64 *)(st + 0x15) = 1ull;
    *(volatile ua_u64 *)(st + 0x1b) = 0ull;
    return st;
}

#if !defined(HOST_TEST) && !defined(__APPLE__)
__attribute__((section(".text.ce_eihigh")))
#endif
u8 *cineei_mask_exp_high(u8 *st) {
    const u8 *lp = st - OFF_EXPHIGH_ST_TO_LOG_VAL;
    u32 log_mode = *(const volatile u32 *)lp;
    u8  log_inh  = *(const volatile u8  *)(lp + OFF_LOG_VAL_TO_LOG_INH);
    u32 base_iso = *(const volatile u32 *)(st - OFF_EXPHIGH_ST_TO_BASE_VAL);
    *(volatile u8 *)(st + 0x14) = (u8)!(log_mode == 3u && log_inh == 0u && base_iso == 1u);
    /* ei_enum 6 (ISO 640) = 1; ISO 800..12800 (bytes 0x1c..0x28, 13 B) = 0 */
    *(volatile ua_u64 *)(st + 0x1b) = 1ull;
    *(volatile ua_u64 *)(st + 0x21) = 0ull;
    /* ISO 16000..51200 (bytes 0x29..0x2e, 6 B) = 1 */
    *(volatile ua_u32 *)(st + 0x29) = 0x01010101u;
    *(volatile ua_u16 *)(st + 0x2d) = 0x0101u;
    return st;
}

/* Pure functional core matching both ARM64 wire-ISO trampolines (0x352a678 & 0x344daf8) */
#ifdef HOST_TEST
u32 cineei_resolve_iso_step(u32 orig_iso, u32 log_shooting, u32 base_sens) {
    if ((log_shooting == 2u || log_shooting == 3u) && (base_sens == 1u || base_sens == 2u)) {
        return (base_sens == 2u) ? 0x14u : 0x0eu;
    }
    return orig_iso;
}
#endif
