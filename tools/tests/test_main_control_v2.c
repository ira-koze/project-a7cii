/* Host unit tests for main_control_v2.c (compiled with -DHOST_TEST -Wall -Wextra -Werror -O2). */
#include <stdio.h>
#include <stdlib.h>

#define CHECK(cond) do { \
    if (!(cond)) { \
        fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
        exit(1); \
    } \
} while (0)

typedef unsigned char      u8;
typedef unsigned int       u32;
typedef unsigned long long u64;
typedef u8 (*cond_fn_t)(void);

extern u8  main_desc_cond_hook(cond_fn_t orig_cond, u64 idx_x8);
extern u32 main_ev_to_mid_hook(void *util, u32 ev);
extern u32 main_leaf_icon_hook(u32 leaf_icon, u32 mid);

static u8    g_flex_state = 0;
static int   g_flex_calls = 0;
static u8    g_gamma_state = 0;
static int   g_gamma_calls = 0;
static int   g_orig_cond_calls = 0;
static u8    g_orig_cond_ret = 0;
static int   g_orig_ev_calls = 0;
static void *g_last_util = 0;
static u32   g_last_ev = 0;

u8 appfw_cond_flex(void) {
    g_flex_calls++;
    return g_flex_state;
}

u8 appfw_cond_gamma_assist(void) {
    g_gamma_calls++;
    return g_gamma_state;
}

static u8 mock_orig_cond(void) {
    g_orig_cond_calls++;
    return g_orig_cond_ret;
}

u32 appfw_orig_ev_to_mid(void *util, u32 ev) {
    g_orig_ev_calls++;
    g_last_util = util;
    g_last_ev = ev;
    return ev ^ 0x5555u;
}

int main(void) {
    int desc_cases = 0;
    /* 1. Verify ALL 73 Main 1/2 descriptors across ALL combinations of (flex, gamma_assist, orig_ret) */
    for (int flex = 0; flex <= 1; flex++) {
        for (int gamma = 0; gamma <= 1; gamma++) {
            g_flex_state = (u8)flex;
            g_gamma_state = (u8)gamma;
            u8 m1_shutter = 0, m2_shutter = 0, m1_scopes = 0, m2_scopes = 0;
            for (u64 idx = 0; idx < 73u; idx++) {
                for (u8 orig_ret = 0; orig_ret <= 1; orig_ret++) {
                    desc_cases++;
                    g_orig_cond_ret = orig_ret;
                    int b_orig = g_orig_cond_calls;
                    int b_flex = g_flex_calls;
                    int b_gamma = g_gamma_calls;
                    u8 res = main_desc_cond_hook(mock_orig_cond, idx * 8u);
                    if (idx == 13u) {
                        CHECK(g_orig_cond_calls == b_orig);
                        CHECK(g_flex_calls == b_flex + 1);
                        CHECK(g_gamma_calls == b_gamma);
                        CHECK(res == (u8)(flex == 0));
                        m1_shutter = res;
                    } else if (idx == 69u) {
                        CHECK(g_orig_cond_calls == b_orig);
                        CHECK(g_flex_calls == b_flex + 1);
                        CHECK(g_gamma_calls == b_gamma);
                        CHECK(res == (u8)(flex != 0));
                        m2_shutter = res;
                    } else if (idx == 30u) {
                        CHECK(g_orig_cond_calls == b_orig);
                        CHECK(g_flex_calls == b_flex);
                        CHECK(g_gamma_calls == b_gamma + 1);
                        CHECK(res == (u8)(gamma == 0));
                        m1_scopes = res;
                    } else if (idx == 65u) {
                        CHECK(g_orig_cond_calls == b_orig);
                        CHECK(g_flex_calls == b_flex);
                        CHECK(g_gamma_calls == b_gamma + 1);
                        CHECK(res == (u8)(gamma != 0));
                        m2_scopes = res;
                    } else {
                        CHECK(g_orig_cond_calls == b_orig + 1);
                        CHECK(g_flex_calls == b_flex);
                        CHECK(g_gamma_calls == b_gamma);
                        CHECK(res == orig_ret);
                    }
                }
            }
            /* Strict mutual exclusion + completeness invariants:
             *  - Shutter Mode ALWAYS appears in exactly 1 slot across Main 1/2
             *  - Cinema Scopes ALWAYS appears in exactly 1 slot: Main 1 (1,16) when Log!=Off OR Main 2 (2,17) when Log==Off
             *  - Main 1 (1,16) is ALWAYS occupied by exactly 1 tile: Gamma Disp. Assist Typ. OR Cinema Scopes */
            CHECK((m1_shutter ^ m2_shutter) == 1u);
            CHECK((m1_scopes ^ m2_scopes) == 1u);
            CHECK(((u8)gamma ^ m1_scopes) == 1u);
        }
    }

    /* 2. Verify Custom Key event -> mid hook */
    int dummy_util = 42;
    g_orig_ev_calls = 0;
    CHECK(main_ev_to_mid_hook(&dummy_util, 0x021600c7u) == 0x19fu);
    CHECK(main_ev_to_mid_hook(&dummy_util, 0x021600c8u) == 0x19fu);
    CHECK(g_orig_ev_calls == 0);

    const u32 passthrough[] = {
        0x00000000u, 0x20000001u,
        0x021600a4u, 0x021600a5u, /* dsqmenu_c2_v1 */
        0x021600a9u, 0x021600aau, /* ISO/EI */
        0x021a005au, 0x021a005bu, /* Base ISO Switch */
        0x021d0008u, 0x021d000au, /* Main Menu / HOME */
        0x021600c6u, 0x021600c9u, /* immediate neighbors of 0x21600c7/c8 */
    };
    for (unsigned i = 0; i < sizeof(passthrough) / sizeof(passthrough[0]); i++) {
        u32 ev = passthrough[i];
        int before = g_orig_ev_calls;
        u32 r = main_ev_to_mid_hook(&dummy_util, ev);
        CHECK(g_orig_ev_calls == before + 1);
        CHECK(g_last_util == &dummy_util);
        CHECK(g_last_ev == ev);
        CHECK(r == (ev ^ 0x5555u));
    }

    /* 3. Verify leaf_icon_hook (ALL 11 Cinema Lab fallback 70x60 icons with zero writes to peer leaves!) */
    static const struct { u32 mid; u32 icon; } expected_icons[] = {
        { 0x414u, 0x02004879u }, /* De-Squeeze Display  -> Aspect Marker frame */
        { 0x415u, 0x02001d05u }, /* Cinema Scopes       -> wordless Metering Mode reticle (NOT Pixel Shift 0x02002f7b, NOT Audio 0x02002f72!) */
        { 0x434u, 0x02003b52u }, /* FF 4K 60p           -> Rec Frame Rate */
        { 0x41fu, 0x02002f73u }, /* Cinema Frame Guides -> Marker Display crosshairs */
        { 0x421u, 0x02000de8u }, /* Frame Guide Matte   -> Aspect Ratio matte frames */
        { 0x25au, 0x02003b43u }, /* Monitor LUT         -> Select LUT */
        { 0x255u, 0x02002396u }, /* Focus Rack A-B      -> AF Transition Speed */
        { 0x422u, 0x02002290u }, /* Film Recipes        -> Creative Look */
        { 0x0d3u, 0x0200483fu }, /* Pano Crop (XPAN)    -> Crop frame */
        { 0x143u, 0x02000de0u }, /* Stills FX           -> Picture Effect FX */
        { 0x278u, 0x0200485bu }, /* Cinema HUD          -> Select Finder/Monitor HUD */
    };
    int icon_cases = 0;
    for (unsigned i = 0; i < sizeof(expected_icons) / sizeof(expected_icons[0]); i++) {
        u32 mid = expected_icons[i].mid;
        u32 exp = expected_icons[i].icon;
        u32 got = main_leaf_icon_hook(0xffffffffu, mid);
        CHECK(got == exp);
        CHECK(got != 0x02002f7bu); /* Regression guard: NEVER reuse Pixel Shift icon! */
        CHECK(got != 0x02002f72u); /* Regression guard: NEVER reuse Audio Level icon! */
        CHECK(main_leaf_icon_hook(0x02001234u, mid) == 0x02001234u); /* Existing icon always preserved */
        icon_cases += 2;
        /* Pairwise uniqueness across all 11 Cinema Lab fallback icons */
        for (unsigned j = i + 1; j < sizeof(expected_icons) / sizeof(expected_icons[0]); j++) {
            CHECK(expected_icons[i].mid != expected_icons[j].mid);
            CHECK(expected_icons[i].icon != expected_icons[j].icon);
        }
    }
    /* Non-Cinema-Lab / already-iconed leaves remain 100% untouched */
    CHECK(main_leaf_icon_hook(0xffffffffu, 0x413u) == 0xffffffffu); /* Neighbor Display LUT untouched */
    CHECK(main_leaf_icon_hook(0xffffffffu, 0x416u) == 0xffffffffu); /* Neighbor untouched */
    CHECK(main_leaf_icon_hook(0xffffffffu, 0x12fu) == 0xffffffffu); /* Pixel Shift mid untouched */
    CHECK(main_leaf_icon_hook(0x02002f7bu, 0x12fu) == 0x02002f7bu); /* Pixel Shift native icon preserved */
    CHECK(main_leaf_icon_hook(0x02004b57u, 0x09au) == 0x02004b57u); /* Stills Main 1 (1,19) Open Gate 4K AoV icon untouched */
    CHECK(main_leaf_icon_hook(0x020047deu, 0x09eu) == 0x020047deu); /* Embed LUT untouched */
    CHECK(main_leaf_icon_hook(0x02003aeau, 0x09cu) == 0x02003aeau); /* Log Shooting untouched */
    CHECK(main_leaf_icon_hook(0x02002f7du, 0x19fu) == 0x02002f7du); /* Shutter Mode untouched */
    icon_cases += 8;

    printf("ALL main_control_v2 host unit tests PASSED (%d descriptor cases + 14 event cases + %d icon cases)!\n",
           desc_cases, icon_cases);
    return 0;
}
