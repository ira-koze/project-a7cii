/*
 * cineei_stubs_v1.c — Pure, stateless Dual-CPU Cine EI (ISO 800 / 3200) appFw.so getter stubs
 * Target: Sony ILCE-7CM2 (a7C II, Ver. 2.01) appFw.so RX code cave (0x1656900..0x1656aff)
 *
 * Every stub tail-branches from a Sony getter's `ret`, writes exact verified fields, and returns x0:
 *   1. 0x288e3b0 (HighBaseISO_step 0x288e3a0 -> 0x7eebf90): sets *p = 0x14 (ISO 3200)
 *   2. 0x2868fa4 (Cine EI Quick thresh 0x2868f94 -> 0x7e6ff10): sets *p = 0x0d (ei_enum 13 = ISO 3200)
 *   3. 0x2867280 (MID 0x09c LogShooting st 0x2867270 -> 0x7e6e480): clears +0x14..+0x18 (all 4 modes)
 *   4. 0x2868f90 (MID 0x1b3 Base ISO st 0x2868f80 -> 0x7e6fef8): clears +0x14 (global), +0x15 (val 0 = 800),
 *      +0x16 (val 1 = 3200); keeps +0x17 (val 2 = '-' / hidden FX3/FX30 rows) = 1
 *   5. 0x2868fe0 (MID 0x1b5 EI Quick st 0x2868fd0 -> 0x7e6ff50, +0x15+ei_enum for 0..25):
 *      clears global (+0x14) and ei_enum 1..19 (+0x16..+0x28 = ISO 200..12800);
 *      inhibits ei_enum 0 (+0x15 = ISO 160) & 20..25 (+0x29..+0x2e = ISO 16000..51200) -> 0 "${v2}.${v3}E"!
 *   6. 0x2869008 (MID 0x1b6 ExpIdxLow st 0x2868ff8 -> 0x7e6ff88, +0x15+ei_enum for 0..13):
 *      clears global (+0x14) and ei_enum 1..13 (+0x16..+0x22 = ISO 200..3200, -2.0E..+2.0E);
 *      inhibits ei_enum 0 (+0x15 = ISO 160).
 *   7. 0x2869030 (MID 0x1b7 ExpIdxHigh st 0x2869020 -> 0x7e6ffc0, +0x15+ei_enum for 6..25):
 *      clears global (+0x14) and ei_enum 7..19 (+0x1c..+0x28 = ISO 800..12800, -2.0E..+2.0E);
 *      inhibits ei_enum 6 (+0x1b = ISO 640) & 20..25 (+0x29..+0x2e = ISO 16000..51200).
 *
 * ZERO mutable globals (.data = 0, .bss = 0).
 */

typedef unsigned char u8;
typedef unsigned int  u32;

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
    *(volatile u32 *)(st + 0x14) = 0u; /* global + Off + Flex + Quick */
    *(volatile u8  *)(st + 0x18) = 0u; /* Cine EI (val = 3) */
    return st;
}

#if !defined(HOST_TEST) && !defined(__APPLE__)
__attribute__((section(".text.ce_baseiso")))
#endif
u8 *cineei_clr_base_iso(u8 *st) {
    /* +0x14=0 (global), +0x15=0 (val 0 = 800), +0x16=0 (val 1 = 3200), +0x17=1 (inhibit val 2 / hidden rows) */
    *(volatile u32 *)(st + 0x14) = 0x01000000u;
    return st;
}

#if !defined(HOST_TEST) && !defined(__APPLE__)
__attribute__((section(".text.ce_eiquick")))
#endif
u8 *cineei_mask_ei_quick(u8 *st) {
    *(volatile u8 *)(st + 0x14) = 0u; /* global enabled */
    *(volatile u8 *)(st + 0x15) = 1u; /* ei_enum 0 (ISO 160) inhibited */
    for (u32 o = 0x16u; o <= 0x28u; o++) *(volatile u8 *)(st + o) = 0u; /* ISO 200..12800 */
    for (u32 o = 0x29u; o <= 0x2eu; o++) *(volatile u8 *)(st + o) = 1u; /* ISO 16000..51200 inhibited */
    return st;
}

#if !defined(HOST_TEST) && !defined(__APPLE__)
__attribute__((section(".text.ce_eilow")))
#endif
u8 *cineei_mask_exp_low(u8 *st) {
    *(volatile u8 *)(st + 0x14) = 0u; /* global enabled */
    *(volatile u8 *)(st + 0x15) = 1u; /* ei_enum 0 (ISO 160) inhibited */
    for (u32 o = 0x16u; o <= 0x22u; o++) *(volatile u8 *)(st + o) = 0u; /* ISO 200..3200 (-2.0E..+2.0E) */
    return st;
}

#if !defined(HOST_TEST) && !defined(__APPLE__)
__attribute__((section(".text.ce_eihigh")))
#endif
u8 *cineei_mask_exp_high(u8 *st) {
    *(volatile u8 *)(st + 0x14) = 0u; /* global enabled */
    *(volatile u8 *)(st + 0x1b) = 1u; /* ei_enum 6 (ISO 640) inhibited */
    for (u32 o = 0x1cu; o <= 0x28u; o++) *(volatile u8 *)(st + o) = 0u; /* ISO 800..12800 (-2.0E..+2.0E) */
    for (u32 o = 0x29u; o <= 0x2eu; o++) *(volatile u8 *)(st + o) = 1u; /* ISO 16000..51200 inhibited */
    return st;
}
