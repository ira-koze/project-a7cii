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

/* Entry 1 (0x1656800): Replaces ret @ 0x28a06d8 (PRM_home_screen_state st @ 0x8025640)
   Clears global inhibit (+0x14) and all 4 state inhibits (+0x15..+0x18: OFF, ON_CURSOR_OFF,
   ON_CURSOR_ON, TEMP_OFF) without touching +0x00..+0x13 or +0x19.. */
__attribute__((section(".text.big6_home")))
u8 *big6_clr_home_state(u8 *st) {
    *(volatile u32 *)(st + 0x14) = 0u;
    *(volatile u8  *)(st + 0x18) = 0u;
    return st;
}

/* Entry 2: Replaces ret @ 0x286c5ec (MID 0x3eb Swipe Down st @ 0x7e72e90)
   Clears global inhibit (+0x14), row 0 Open Home Screen (+0x15), row 1 Off (+0x16), and +0x17 pad.
   HAITA[0x07c4] is already unconditional (0x28bbb68). */
__attribute__((section(".text.big6_swipe")))
u8 *big6_clr_swipe_down(u8 *st) {
    *(volatile u32 *)(st + 0x14) = 0u;
    return st;
}
