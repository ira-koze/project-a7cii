/*
 * main_control_v1.c — Pure, stateless Main Control & Custom Key hooks for Sony ILCE-7CM2 (a7C II Ver. 2.01)
 * RX code cave: 0x1657300..0x16575ff (ZERO .data, ZERO .bss, 100% PC-relative / ASLR-safe).
 *
 * Hook 1 (0x1b60750: blr x0 -> bl main_desc_cond_tramp inside Main 1/2 builder 0x1b606f0):
 *   - Descriptor [13] (idx_x8 == 13*8, repurposed dead ND Filter -> Shutter Mode on Main 1 slot (1,3)):
 *       Returns !appfw_cond_flex() (1 in Movie M/S/A/P/S&Q, 0 in Flex Exposure where Tv A/M owns (1,3)).
 *   - Descriptor [69] (idx_x8 == 69*8, repurposed dead Mic Directivity -> Shutter Mode on Main 2 slot (2,12)):
 *       Returns appfw_cond_flex() != 0 (1 in Flex Exposure, 0 otherwise — zero duplicate mid across pages).
 *   - All other 71 descriptors: tail-call orig_cond() directly.
 *
 * Hook 2 (0x1b6c944: bl 0x1b5edc0 -> bl main_ev_to_mid_hook inside 0x1b6c920 ev->mid lookup):
 *   - Donor press/release event pair (0x021600c7 / 0x021600c8, stolen from hidden ND Filter 0x1bc which
 *     is already wired across 33 shooting screens via generic handler 0x524, identical to dsqmenu_c2_v1):
 *       Returns menu_id 0x19f (Shutter Mode) so Shutter Mode works as a native Movie Custom Key!
 *   - All other events: tail-call appfw_orig_ev_to_mid(util, ev).
 */

typedef unsigned char      u8;
typedef unsigned int       u32;
typedef unsigned long long u64;

typedef u8 (*cond_fn_t)(void);

extern u8  appfw_cond_flex(void);
extern u32 appfw_orig_ev_to_mid(void *util, u32 ev);

#define MAIN_DESC_SHUTTER_MODE_M1_OFF (13u * 8u)
#define MAIN_DESC_SHUTTER_MODE_M2_OFF (69u * 8u)

#define EV_SHUTTER_MODE_ON   0x021600c7u
#define EV_SHUTTER_MODE_OFF  0x021600c8u
#define MID_SHUTTER_MODE     0x19fu

#ifndef HOST_TEST
/* Entry 1 (0x1657300): Naked trampoline called by `bl` at 0x1b60750.
 * At 0x1b60750: x0 = desc->cond fn ptr, x22 = descriptor index * 8 (callee-saved).
 * Passes x1 = x22 to main_desc_cond_hook(orig_cond, idx_x8). */
__attribute__((naked, section(".text.entry_cond_tramp")))
void main_desc_cond_tramp(void) {
    __asm__ volatile(
        "mov x1, x22\n"
        "b   main_desc_cond_hook\n"
    );
}
#endif

#if !defined(HOST_TEST) && !defined(__APPLE__)
__attribute__((section(".text.entry_cond_hook")))
#endif
u8 main_desc_cond_hook(cond_fn_t orig_cond, u64 idx_x8) {
    if (idx_x8 == MAIN_DESC_SHUTTER_MODE_M1_OFF) {
        return (u8)(appfw_cond_flex() == 0u);
    }
    if (idx_x8 == MAIN_DESC_SHUTTER_MODE_M2_OFF) {
        return (u8)(appfw_cond_flex() != 0u);
    }
    return orig_cond();
}

#if !defined(HOST_TEST) && !defined(__APPLE__)
__attribute__((section(".text.entry_ev_to_mid")))
#endif
u32 main_ev_to_mid_hook(void *util, u32 ev) {
    if (ev == EV_SHUTTER_MODE_ON || ev == EV_SHUTTER_MODE_OFF) {
        return MID_SHUTTER_MODE;
    }
    return appfw_orig_ev_to_mid(util, ev);
}
