/*
 * main_control_v2.c — Pure, stateless Main Control, Icon & Custom Key hooks for Sony ILCE-7CM2 (a7C II Ver. 2.01)
 * RX code cave: 0x1657300..0x16573df (224 B budget — strictly before markers_og_c2_v1 Slice A @ 0x16573e0,
 * ZERO .data, ZERO .bss, 100% PC-relative / ASLR-safe, 0 ADRP, 0 LSE).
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
 *   - All other 69 descriptors: tail-call orig_cond() directly (Stills Main 1 stays stock max_slot=18 for battery corner clearance).
 *
 * Hook 2 (0x1b6c944: bl 0x1b5edc0 -> bl main_ev_to_mid_hook inside 0x1b6c920 ev->mid lookup):
 *   - Donor press/release event pair (0x021600c7 / 0x021600c8, stolen from hidden ND Filter 0x1bc which
 *     is already wired across 33 shooting screens via generic handler 0x524, identical to dsqmenu_c2_v1):
 *       Returns menu_id 0x19f (Shutter Mode) so Shutter Mode works as a native Movie Custom Key!
 *   - All other events: tail-call appfw_orig_ev_to_mid(util, ev).
 *
 * Hook 3 (0x1b63950: ldr w20, [x0, #0x60] -> bl main_leaf_icon_tramp inside leaf_icon_impl 0x1b6393c):
 *   - Supplies distinct, visually verified 70x60 Sony icons for all 11 iconless (leaf+0x60 == 0xffffffff)
 *     Cinema Lab leaves with ZERO bytes written inside any peer's guarded leaf:
 *       * De-Squeeze Display  (mid=0x414) -> 0x02004879 (Aspect Marker frame)
 *       * Cinema Scopes       (mid=0x415) -> 0x02001d05 (Metering Mode reticle — distinct from Pixel Shift 0x02002f7b!)
 *       * FF 4K 60p           (mid=0x434) -> 0x02003b52 (Rec Frame Rate)
 *       * Cinema Frame Guides (mid=0x41f) -> 0x02002f73 (Marker Display crosshairs)
 *       * Frame Guide Matte   (mid=0x421) -> 0x02000de8 (Aspect Ratio matte frames)
 *       * Monitor LUT         (mid=0x25a) -> 0x02003b43 (Select LUT)
 *       * Focus Rack A-B      (mid=0x255) -> 0x02002396 (AF Transition Speed)
 *       * Film Recipes        (mid=0x422) -> 0x02002290 (Creative Look)
 *       * Pano Crop (XPAN)    (mid=0x0d3) -> 0x0200483f (Crop frame)
 *       * Stills FX           (mid=0x143) -> 0x02000de0 (Picture Effect FX)
 *       * Cinema HUD          (mid=0x278) -> 0x0200485b (Select Finder/Monitor HUD)
 */

typedef unsigned char      u8;
typedef unsigned short     u16;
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
#define MID_FF60P            0x434u
#define MID_FRAME_GUIDES     0x41fu
#define MID_GUIDE_MATTE      0x421u
#define MID_MONITOR_LUT      0x25au
#define MID_FOCUS_RACK       0x255u
#define MID_FILM_RECIPES     0x422u
#define MID_PANO_CROP        0x0d3u
#define MID_STILLS_FX        0x143u
#define MID_CINEMA_HUD       0x278u

#define ICON_MISSING         0xffffffffu
#define ICON_BASE_HI         0x02000000u
#define ICON_DESQUEEZE_70X60 0x02004879u /* Verified 70x60 Aspect Marker frame in image_02_32_IPSX.uxc */
#define ICON_SCOPES_70X60    0x02001d05u /* Verified 70x60 wordless Metering Mode reticle in image_00_32_IPSX.uxc (distinct from Pixel Shift 0x02002f7b & Audio 0x02002f72!) */

typedef struct {
    u16 mid;
    u16 ic_lo;
} leaf_icon_map_t;

/* Compact 44 B read-only table inside RX cave (all Sony 70x60 icons share 0x0200xxxx prefix) */
#if !defined(HOST_TEST) && !defined(__APPLE__)
__attribute__((used, section(".rodata.icon_tbl")))
#else
__attribute__((used))
#endif
static const leaf_icon_map_t CINEMA_LAB_ICONS[11] = {
    { MID_DESQUEEZE,    0x4879u }, /* De-Squeeze Display  -> Aspect Marker frame   (image_02) */
    { MID_CINEMA_SCOPES,0x1d05u }, /* Cinema Scopes       -> Metering Mode reticle (image_00) */
    { MID_FF60P,        0x3b52u }, /* FF 4K 60p           -> Rec Frame Rate        (image_01) */
    { MID_FRAME_GUIDES, 0x2f73u }, /* Cinema Frame Guides -> Marker Display frame  (image_01) */
    { MID_GUIDE_MATTE,  0x0de8u }, /* Frame Guide Matte   -> Aspect Ratio frames   (image_00) */
    { MID_MONITOR_LUT,  0x3b43u }, /* Monitor LUT         -> Select LUT            (image_01) */
    { MID_FOCUS_RACK,   0x2396u }, /* Focus Rack A-B      -> AF Transition Speed   (image_01) */
    { MID_FILM_RECIPES, 0x2290u }, /* Film Recipes        -> Creative Look         (image_01) */
    { MID_PANO_CROP,    0x483fu }, /* Pano Crop (XPAN)    -> Crop frame            (image_02) */
    { MID_STILLS_FX,    0x0de0u }, /* Stills FX           -> Picture Effect FX     (image_00) */
    { MID_CINEMA_HUD,   0x485bu }, /* Cinema HUD          -> Select Finder/Monitor (image_02) */
};

#ifndef HOST_TEST
__attribute__((naked, section(".text.entry_cond_tramp")))
void main_desc_cond_tramp(void) {
    __asm__ volatile(
        "cmp  x22, #0x68\n"
        "b.eq 1f\n"
        "cmp  x22, #0x228\n"
        "b.eq 1f\n"
        "cmp  x22, #0xf0\n"
        "b.eq 2f\n"
        "cmp  x22, #0x208\n"
        "b.eq 2f\n"
        "br   x0\n"
        "1:\n"
        "str  x30, [sp, #-16]!\n"
        "bl   appfw_cond_flex\n"
        "cmp  x22, #0x68\n"
        "b    3f\n"
        "2:\n"
        "str  x30, [sp, #-16]!\n"
        "bl   appfw_cond_gamma_assist\n"
        "cmp  x22, #0xf0\n"
        "3:\n"
        "cset w8, eq\n"
        "tst  w0, #0xff\n"
        "cset w0, ne\n"
        "eor  w0, w0, w8\n"
        "ldr  x30, [sp], #16\n"
        "ret\n"
    );
}
#else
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
#endif

#if !defined(HOST_TEST) && !defined(__APPLE__)
__attribute__((section(".text.entry_ev_to_mid")))
#endif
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
        "ldr  w20, [x0, #0x60]\n"
        "cmn  w20, #1\n"
        "b.ne 2f\n"
        "adr  x8, CINEMA_LAB_ICONS\n"
        "mov  w9, #11\n"
        "1:\n"
        "ldr  w10, [x8], #4\n"
        "cmp  w21, w10, uxth\n"
        "b.eq 3f\n"
        "subs w9, w9, #1\n"
        "b.ne 1b\n"
        "2:\n"
        "ret\n"
        "3:\n"
        "lsr  w20, w10, #16\n"
        "orr  w20, w20, #0x02000000\n"
        "ret\n"
    );
}
#else
u32 main_leaf_icon_hook(u32 leaf_icon, u32 mid) {
    if (leaf_icon == ICON_MISSING) {
        for (u32 i = 0u; i < (u32)(sizeof(CINEMA_LAB_ICONS) / sizeof(CINEMA_LAB_ICONS[0])); i++) {
            if ((u32)CINEMA_LAB_ICONS[i].mid == mid) {
                return ICON_BASE_HI | (u32)CINEMA_LAB_ICONS[i].ic_lo;
            }
        }
    }
    return leaf_icon;
}
#endif
