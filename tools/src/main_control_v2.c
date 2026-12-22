/*
 * main_control_v2.c — Pure, stateless Main Control, Icon & Custom Key hooks for Sony ILCE-7CM2 (a7C II Ver. 2.01)
 * RX code cave: 0x1657300..0x16575ff (768 B budget, ZERO .data, ZERO .bss, 100% PC-relative / ASLR-safe).
 *
 * Hook 1 (0x1b60750: blr x0 -> bl main_desc_cond_tramp inside Main 1/2 builder 0x1b606f0):
 *   - Descriptor [13] (idx_x8 == 13*8, repurposed dead ND Filter -> Shutter Mode on Main 1 slot (1,3)):
 *       Returns !appfw_cond_flex() (1 in Movie M/S/A/P/S&Q, 0 in Flex Exposure where Tv A/M owns (1,3)).
 *   - Descriptor [69] (idx_x8 == 69*8, repurposed dead Mic Directivity -> Shutter Mode on Main 2 slot (2,12)):
 *       Returns appfw_cond_flex() != 0 (1 in Flex Exposure, 0 otherwise — zero duplicate mid across pages).
 *   - Descriptor [30] (idx_x8 == 30*8, repurposed dead desc -> Cinema Scopes on Main 1 slot (1,16)):
 *       Returns !appfw_cond_gamma_assist() (0x1be3258 == 0: 1 in Movie/S&Q/TL when Log Shooting != Off,
 *       0 in Stills or Log Shooting == Off where [57] Gamma Disp. Assist Typ. owns (1,16)!).
 *       Fills the empty box right next to Display LUT (1,15) with 1-tap Cinema Scopes (ZERO duplicate LUT icons!).
 *   - Descriptor [65] (idx_x8 == 65*8, repurposed dead desc -> Cinema Scopes on Main 2 slot (2,17)):
 *       Returns appfw_cond_gamma_assist() != 0 (1 when Log Shooting == Off, 0 when Log Shooting != Off —
 *       strictly mutually exclusive with [30] so mid=0x415 NEVER duplicates across Main 1 & Main 2!).
 *   - All other 69 descriptors: tail-call orig_cond() directly (including [67] Open Gate on Stills Main 1 (1,19)).
 *
 * Hook 2 (0x1b6c944: bl 0x1b5edc0 -> bl main_ev_to_mid_hook inside 0x1b6c920 ev->mid lookup):
 *   - Donor press/release event pair (0x021600c7 / 0x021600c8, stolen from hidden ND Filter 0x1bc which
 *     is already wired across 33 shooting screens via generic handler 0x524, identical to dsqmenu_c2_v1):
 *       Returns menu_id 0x19f (Shutter Mode) so Shutter Mode works as a native Movie Custom Key!
 *   - All other events: tail-call appfw_orig_ev_to_mid(util, ev).
 *
 * Hook 3 (0x1b63950: ldr w20, [x0, #0x60] -> bl main_leaf_icon_tramp inside leaf_icon_impl 0x1b6393c):
 *   - Supplies crisp native 70x60 Aspect/Frame icon (0x02004879) for De-Squeeze Display (mid=0x414)
 *     when leaf+0x60 == 0xffffffff, with ZERO bytes written inside dsqmenu_c2_v1's guarded leaf!
 *   - Supplies crisp native 70x60 3D Multi-Plane Scope/Graph Grid icon (0x02002f7b, dead Pixel Shift leaf)
 *     for Cinema Scopes (mid=0x415) when leaf+0x60 == 0xffffffff, with ZERO bytes written inside
 *     scope_osd_c2_v1's guarded leaf!
 */

typedef unsigned char      u8;
typedef unsigned int       u32;
typedef unsigned long long u64;

typedef u8 (*cond_fn_t)(void);

extern u8  appfw_cond_flex(void);
extern u8  appfw_cond_gamma_assist(void);
extern u32 appfw_orig_ev_to_mid(void *util, u32 ev);

#define MAIN_DESC_SHUTTER_MODE_M1_OFF (13u * 8u)
#define MAIN_DESC_SCOPES_M1_OFF       (30u * 8u)
#define MAIN_DESC_SCOPES_M2_OFF       (65u * 8u)
#define MAIN_DESC_SHUTTER_MODE_M2_OFF (69u * 8u)

#define EV_SHUTTER_MODE_ON   0x021600c7u
#define EV_SHUTTER_MODE_OFF  0x021600c8u
#define MID_SHUTTER_MODE     0x19fu

#define MID_DESQUEEZE        0x414u
#define MID_CINEMA_SCOPES    0x415u
#define ICON_MISSING         0xffffffffu
#define ICON_DESQUEEZE_70X60 0x02004879u /* Verified 70x60 Aspect/Frame icon in image_02_32_IPSX.uxc */
#define ICON_SCOPES_70X60    0x02002f7bu /* Visually verified 70x60 3D Multi-Plane Scope/Graph Grid icon in image_01_32_IPSX.uxc (wordless, vis9=0 on a7C II) */

#ifndef HOST_TEST
__attribute__((naked, section(".text.entry_cond_tramp")))
void main_desc_cond_tramp(void) {
    __asm__ volatile(
        "mov x1, x22\n"
        "b   main_desc_cond_hook\n"
    );
}
#endif

__attribute__((section(".text.entry_cond_hook")))
u8 main_desc_cond_hook(cond_fn_t orig_cond, u64 idx_x8) {
    if (idx_x8 == MAIN_DESC_SHUTTER_MODE_M1_OFF) {
        return (u8)(appfw_cond_flex() == 0u);
    }
    if (idx_x8 == MAIN_DESC_SHUTTER_MODE_M2_OFF) {
        return (u8)(appfw_cond_flex() != 0u);
    }
    if (idx_x8 == MAIN_DESC_SCOPES_M1_OFF) {
        return (u8)(appfw_cond_gamma_assist() == 0u);
    }
    if (idx_x8 == MAIN_DESC_SCOPES_M2_OFF) {
        return (u8)(appfw_cond_gamma_assist() != 0u);
    }
    return orig_cond();
}

__attribute__((section(".text.entry_ev_to_mid")))
u32 main_ev_to_mid_hook(void *util, u32 ev) {
    if (ev == EV_SHUTTER_MODE_ON || ev == EV_SHUTTER_MODE_OFF) {
        return MID_SHUTTER_MODE;
    }
    return appfw_orig_ev_to_mid(util, ev);
}

#ifndef HOST_TEST
__attribute__((naked, section(".text.entry_icon_tramp")))
void main_leaf_icon_tramp(void) {
    __asm__ volatile(
        "ldr  w0, [x0, #0x60]\n"
        "mov  w1, w21\n"
        "stp  x29, x30, [sp, #-16]!\n"
        "bl   main_leaf_icon_hook\n"
        "mov  w20, w0\n"
        "ldp  x29, x30, [sp], #16\n"
        "ret\n"
    );
}
#endif

__attribute__((section(".text.entry_icon_hook")))
u32 main_leaf_icon_hook(u32 leaf_icon, u32 mid) {
    if (leaf_icon == ICON_MISSING) {
        if (mid == MID_DESQUEEZE) {
            return ICON_DESQUEEZE_70X60;
        }
        if (mid == MID_CINEMA_SCOPES) {
            return ICON_SCOPES_70X60;
        }
    }
    return leaf_icon;
}
