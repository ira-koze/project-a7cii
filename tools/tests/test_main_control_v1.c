/* Host unit tests for main_control_v1.c (compiled with -DHOST_TEST -Wall -Wextra -Werror -O2). */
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

static u8    g_flex_state = 0;
static int   g_flex_calls = 0;
static int   g_orig_cond_calls = 0;
static u8    g_orig_cond_ret = 0;
static int   g_orig_ev_calls = 0;
static void *g_last_util = 0;
static u32   g_last_ev = 0;

u8 appfw_cond_flex(void) {
    g_flex_calls++;
    return g_flex_state;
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
    /* 1. Verify all 73 Main 1/2 descriptors in BOTH !Flex and Flex modes */
    for (int flex = 0; flex <= 1; flex++) {
        g_flex_state = (u8)flex;
        u8 m1_shown = 0, m2_shown = 0;
        for (u64 idx = 0; idx < 73u; idx++) {
            for (u8 orig_ret = 0; orig_ret <= 1; orig_ret++) {
                g_orig_cond_ret = orig_ret;
                int before_orig = g_orig_cond_calls;
                int before_flex = g_flex_calls;
                u8 res = main_desc_cond_hook(mock_orig_cond, idx * 8u);
                if (idx == 13u) {
                    CHECK(g_orig_cond_calls == before_orig);
                    CHECK(g_flex_calls == before_flex + 1);
                    CHECK(res == (u8)(flex == 0));
                    m1_shown = res;
                } else if (idx == 69u) {
                    CHECK(g_orig_cond_calls == before_orig);
                    CHECK(g_flex_calls == before_flex + 1);
                    CHECK(res == (u8)(flex != 0));
                    m2_shown = res;
                } else {
                    CHECK(g_orig_cond_calls == before_orig + 1);
                    CHECK(g_flex_calls == before_flex);
                    CHECK(res == orig_ret);
                }
            }
        }
        /* Mutual exclusion + completeness invariant: Shutter Mode ALWAYS appears in exactly 1 slot */
        CHECK((m1_shown ^ m2_shown) == 1u);
    }

    /* 2. Verify Custom Key event -> mid hook */
    int dummy_util = 42;
    g_orig_ev_calls = 0;
    CHECK(main_ev_to_mid_hook(&dummy_util, 0x021600c7u) == 0x19fu);
    CHECK(main_ev_to_mid_hook(&dummy_util, 0x021600c8u) == 0x19fu);
    CHECK(g_orig_ev_calls == 0);

    /* Non-matching / neighbor / other suite events pass through untouched */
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

    printf("ALL main_control_v1 host unit tests PASSED (292 descriptor cases + 14 event cases)!\n");
    return 0;
}
