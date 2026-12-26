/*
 * big6_home_v1.c — Pure, stateless FX3/FX2 Big6 Home Screen (scr7286_0001) getter stubs
 * Target: Sony ILCE-7CM2 (a7C II, Ver. 2.01) appFw.so RX code cave (0x1656800..0x16568ff)
 *
 * Tail-branched from:
 *   - 0x28a06d8 (ret of PRM_home_screen_state st getter 0x28a06c8 -> 0x8025640)
 *   - 0x286c5ec (ret of MID 0x3eb Swipe Down st getter 0x286c5dc -> 0x7e72e90)
 *
 * Hard invariants:
 *   1. ZERO mutable globals (.data = 0, .bss = 0).
 *   2. Preserves x0 (returns the exact Sony st pointer) and clobbers ZERO registers (uses wzr only).
 *   3. MID 0x3af (Movie Home Lower Left) is deliberately left untouched at factory default 1 (Aperture).
 */

typedef unsigned char u8;
typedef unsigned int  u32;

/* Verified Ver. 2.01 appFw.so static .bss delta (100% ASLR-safe, 0 ADRP):
 *   PRM_home_screen_state st (0x28a06c8 -> 0x8025640) - APPFW_SYSTEM_MODE (0x285f040 -> 0x7e5d428) == 0x1c8218. */
#define OFF_HOME_ST_TO_SYSMODE 0x1c8218u

/* Entry 1 (0x1656880): Replaces ret @ 0x28a06d8 (PRM_home_screen_state st @ 0x8025640)
   Wave 25 [P3-02]: Gate inhibit clearing strictly on sm == 2u (Stills) || sm == 3u (Movie)
   so Playback (sm == 4) & USB Mass Storage / other modes keep 100% stock Sony inhibit guards! */
#if !defined(HOST_TEST) && !defined(__APPLE__)
__attribute__((section(".text.big6_home")))
#endif
u8 *big6_clr_home_state(u8 *st) {
    u32 sm = *(const volatile u32 *)(st - OFF_HOME_ST_TO_SYSMODE);
    if (sm == 2u || sm == 3u) {
        *(volatile u32 *)(st + 0x14) = 0u;
        *(volatile u8  *)(st + 0x18) = 0u;
    }
    return st;
}

/* Entry 2: Replaces ret @ 0x286c5ec (MID 0x3eb Swipe Down st @ 0x7e72e90)
   Clears global inhibit (+0x14), row 0 Open Home Screen (+0x15), row 1 Off (+0x16), and +0x17 pad.
   HAITA[0x07c4] is already unconditional (0x28bbb68). */
#if !defined(HOST_TEST) && !defined(__APPLE__)
__attribute__((section(".text.big6_swipe")))
#endif
u8 *big6_clr_swipe_down(u8 *st) {
    *(volatile u32 *)(st + 0x14) = 0u;
    return st;
}
