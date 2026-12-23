/*
 * test_big6_home_v1.c — Host unit tests (-O2 -Wall -Wextra -Werror) for big6_home_c2_v2
 *
 * Verifies:
 *   1. big6_clr_home_state (0x8025640) & big6_clr_swipe_down (0x7e72e90) exact byte spans & guard preservation.
 *   2. big6_default_swipe_down (0x1656898, hooked at 0x286c5d8) exact ARM64 machine words in mp_lm[] + behavioral model:
 *      - Cold boot ([+4] == 0): sets [+4] = 1, [+0] = 0 (Open Home Screen), [+8] = 0 (shadow), preserves [+12..].
 *      - Warm session ([+4] == 1): preserves user toggle to Off ([+0] = 1, [+8] = 1) without overwriting!
 *   3. 100% volatile RAM-only guarantee: verifies 0x2a6c730 (NVRAM backup mirror store to 0x83751e0) is NOPed in mp_lm[].
 *   4. All 5 MP_LD visibility writes (container 0x5a66ba4, Swipe Down mode1 0x5a6ad16, vis 0x5a6ad26, rows 0x5a269d2/0x5a26a8a)
 *      and MP_LM_ORDERED ordering (guards -> cave -> hooks) + zero self-overlap.
 */
#include <stdint.h>
#include <stdio.h>
#include <string.h>

typedef uint8_t  u8;
typedef uint32_t u32;
typedef uint64_t u64;

#include "expected_mp_big6_home_c2_v2.h"

extern uint8_t *big6_clr_home_state(uint8_t *st);
extern uint8_t *big6_clr_swipe_down(uint8_t *st);

static int fails = 0;
static int checks = 0;
#define CHECK(cond, ...) do { \
    checks++; \
    if (!(cond)) { printf("FAIL: " __VA_ARGS__); printf("\n"); fails++; } \
} while (0)

static u32 rd_u32_le(const u8 *p) {
    return (u32)p[0] | ((u32)p[1] << 8) | ((u32)p[2] << 16) | ((u32)p[3] << 24);
}

/* Faithful model of big6_default_swipe_down @ 0x1656898 (x0 = 0x7e72e88) */
static u32 *sim_big6_default_swipe_down(u32 *slot) {
    if (slot[1] == 0u) {
        slot[1] = 1u; /* [0x7e72e8c] session-once volatile flag */
        slot[0] = 0u; /* [0x7e72e88] Open Home Screen */
        slot[2] = 0u; /* [0x7e72e90] shadow Open Home Screen */
    }
    return slot;
}

static uint8_t g_fake_bss[0x1c8218u + 0x28u];

int main(void) {
    uint8_t buf[0x28];
    uint32_t *p_sysmode = (uint32_t *)(void *)(g_fake_bss + 0u);
    uint8_t  *p_home_st = g_fake_bss + 0x1c8218u;

    /* 1. Wave 25 [P3-02]: PRM_home_screen_state (0x8025640) clears +0x14..+0x18 STRICTLY in Stills (2) & Movie (3),
     *    and preserves 100% stock Sony inhibit bytes in Playback (4), USB Mass Storage (5/6), and unknown modes! */
    static const u32 modes[8] = { 0u, 1u, 2u, 3u, 4u, 5u, 6u, 99u };
    for (int mi = 0; mi < 8; mi++) {
        u32 sm = modes[mi];
        *p_sysmode = sm;
        memset(p_home_st, 0xA5, 0x28u);
        uint8_t *ret = big6_clr_home_state(p_home_st);
        CHECK(ret == p_home_st, "big6_clr_home_state changed returned ptr (sm=%u)", sm);
        for (int i = 0; i < 0x14; i++) CHECK(p_home_st[i] == 0xA5, "clobbered header byte +0x%x (sm=%u)", i, sm);
        if (sm == 2u || sm == 3u) {
            for (int i = 0x14; i <= 0x18; i++) CHECK(p_home_st[i] == 0, "did not clear home inhibit +0x%x (sm=%u)", i, sm);
        } else {
            for (int i = 0x14; i <= 0x18; i++) CHECK(p_home_st[i] == 0xA5, "P3-02: must preserve stock inhibit +0x%x in sm=%u", i, sm);
        }
        for (int i = 0x19; i < 0x28; i++) CHECK(p_home_st[i] == 0xA5, "clobbered tail byte +0x%x (sm=%u)", i, sm);
    }

    /* 2. MID 0x3eb Swipe Down (0x7e72e90): clears +0x14..+0x17 only, preserves guards */
    memset(buf, 0x5A, sizeof(buf));
    uint8_t *ret = big6_clr_swipe_down(buf);
    CHECK(ret == buf, "big6_clr_swipe_down changed returned ptr");
    for (int i = 0; i < 0x14; i++) CHECK(buf[i] == 0x5A, "clobbered header byte +0x%x", i);
    for (int i = 0x14; i <= 0x17; i++) CHECK(buf[i] == 0, "did not clear swipe inhibit +0x%x", i);
    for (int i = 0x18; i < 0x28; i++) CHECK(buf[i] == 0x5A, "clobbered tail byte +0x%x", i);

    /* 3. Session-once volatile RAM default-enable + user Off override simulation */
    u32 bss_sim[6] = { 1u, 0u, 1u, 0x7e72e90u, 0u, 0x7c4u }; /* factory post-Initialize: val=1(Off), pad=0, shadow=1 */
    u32 *r_ptr = sim_big6_default_swipe_down(bss_sim);
    CHECK(r_ptr == bss_sim, "sim_big6_default_swipe_down return ptr mismatch");
    CHECK(bss_sim[0] == 0u && bss_sim[1] == 1u && bss_sim[2] == 0u, "cold boot must default Swipe Down to 0 (Open Home Screen)");
    CHECK(bss_sim[3] == 0x7e72e90u && bss_sim[5] == 0x7c4u, "must not touch shadow pointer [+0x0c..] or prop ID");
    /* User toggles Swipe Down -> Off (1) during the session: subsequent getter calls must respect 1! */
    bss_sim[0] = 1u;
    bss_sim[2] = 1u;
    sim_big6_default_swipe_down(bss_sim);
    CHECK(bss_sim[0] == 1u && bss_sim[1] == 1u && bss_sim[2] == 1u, "user toggle to Off(1) must be preserved within session");

    /* 4. Verify cave instructions, 0x2a6c730 NVRAM-save NOP, 3 tail hooks, and ordering in mp_lm[] */
    const size_t n_lm = sizeof(mp_lm) / sizeof(mp_lm[0]);
    const size_t n_ld = sizeof(mp_ld) / sizeof(mp_ld[0]);
    CHECK(n_lm <= MP_MAX && n_ld <= MP_MAX, "site count exceeds MP_MAX");
    CHECK(n_ld == sizeof(mp_ld_foff) / sizeof(mp_ld_foff[0]), "mp_ld_foff count mismatch");

    u8 cave_img[128];
    memset(cave_img, 0xFF, sizeof(cave_img));
    int cave_chunks = 0, saw_nvram_nop = 0, saw_h_home = 0, saw_h_clr = 0, saw_h_def = 0;
    size_t last_cave_idx = 0, first_hook_idx = n_lm;

    for (size_t i = 0; i < n_lm; i++) {
        if (mp_lm[i].kind != 1) continue;
        if (mp_lm[i].off >= 0x1656880u && mp_lm[i].off < 0x1656900u) {
            CHECK(mp_lm[i].len == 16, "cave chunk must be 16B");
            memcpy(cave_img + (mp_lm[i].off - 0x1656880u), mp_lm[i].changed, 16);
            cave_chunks++;
            last_cave_idx = i;
        } else {
            if (i < first_hook_idx) first_hook_idx = i;
            if (mp_lm[i].off == 0x2a6c730u) {
                CHECK(mp_lm[i].len == 4 && rd_u32_le(mp_lm[i].stock) == 0xb901e001u && rd_u32_le(mp_lm[i].changed) == 0xd503201fu,
                      "0x2a6c730 NVRAM mirror write must be patched to ARM64 NOP");
                saw_nvram_nop++;
            } else if (mp_lm[i].off == 0x28a06d8u) {
                CHECK(mp_lm[i].len == 4 && rd_u32_le(mp_lm[i].stock) == 0xd65f03c0u, "0x28a06d8 stock must be ret");
                saw_h_home++;
            } else if (mp_lm[i].off == 0x286c5ecu) {
                CHECK(mp_lm[i].len == 4 && rd_u32_le(mp_lm[i].stock) == 0xd65f03c0u, "0x286c5ec stock must be ret");
                saw_h_clr++;
            } else if (mp_lm[i].off == 0x286c5d8u) {
                CHECK(mp_lm[i].len == 4 && rd_u32_le(mp_lm[i].stock) == 0xd65f03c0u, "0x286c5d8 stock must be ret");
                saw_h_def++;
            }
        }
    }
    CHECK(BIG6_CAVE_BYTES <= 128u && (BIG6_CAVE_BYTES % 16u) == 0u, "cave bytes must fit <= 128B budget");
    CHECK(cave_chunks == (int)(BIG6_CAVE_BYTES / 16u), "expected %u x 16B cave chunks", BIG6_CAVE_BYTES / 16u);
    CHECK(last_cave_idx < first_hook_idx, "all cave chunks must precede .text hook writes (MP_LM_ORDERED)");
    CHECK(saw_nvram_nop == 1 && saw_h_home == 1 && saw_h_clr == 1 && saw_h_def == 1, "missing required mp_lm hook/NOP");

    /* Exact machine-word verification of big6_default_swipe_down @ cave + BIG6_DEF_SWIPE_OFF */
    CHECK(rd_u32_le(cave_img + BIG6_DEF_SWIPE_OFF + 0x00u) == 0xb9400410u, "def_swipe+0x00 must be ldr w16, [x0, #4]");
    CHECK(rd_u32_le(cave_img + BIG6_DEF_SWIPE_OFF + 0x04u) == 0x350000b0u, "def_swipe+0x04 must be cbnz w16, +0x14");
    CHECK(rd_u32_le(cave_img + BIG6_DEF_SWIPE_OFF + 0x08u) == 0x52800030u, "def_swipe+0x08 must be mov w16, #1");
    CHECK(rd_u32_le(cave_img + BIG6_DEF_SWIPE_OFF + 0x0cu) == 0xb9000410u, "def_swipe+0x0c must be str w16, [x0, #4]");
    CHECK(rd_u32_le(cave_img + BIG6_DEF_SWIPE_OFF + 0x10u) == 0xb900001fu, "def_swipe+0x10 must be str wzr, [x0]");
    CHECK(rd_u32_le(cave_img + BIG6_DEF_SWIPE_OFF + 0x14u) == 0xb900081fu, "def_swipe+0x14 must be str wzr, [x0, #8]");
    CHECK(rd_u32_le(cave_img + BIG6_DEF_SWIPE_OFF + 0x18u) == 0xd65f03c0u, "def_swipe+0x18 must be ret");

    /* 5. Verify all 5 MP_LD visibility writes and zero self-overlap across mp_lm & mp_ld */
    const u32 want_ld[5] = { 0x5a66ba4u, 0x5a6ad16u, 0x5a6ad26u, 0x5a269d2u, 0x5a26a8au };
    int seen_ld = 0;
    for (size_t i = 0; i < n_ld; i++) {
        CHECK(mp_ld_foff[i] == mp_ld[i].off - 0x10000u, "mp_ld_foff mismatch");
        if (mp_ld[i].kind != 1) continue;
        CHECK(mp_ld[i].len == 2 && mp_ld[i].stock[0] == 0 && mp_ld[i].stock[1] == 0 &&
              mp_ld[i].changed[0] == 1 && mp_ld[i].changed[1] == 0, "MP_LD 2B visibility write mismatch");
        for (int k = 0; k < 5; k++) if (mp_ld[i].off == want_ld[k]) seen_ld++;
    }
    CHECK(seen_ld == 5, "expected all 5 MP_LD visibility writes");

    for (int which = 0; which < 2; which++) {
        const struct mp_site *arr = which == 0 ? mp_lm : mp_ld;
        size_t n = which == 0 ? n_lm : n_ld;
        int seen_w = 0;
        for (size_t i = 0; i < n; i++) {
            if (arr[i].kind == 0) CHECK(!seen_w, "guard after write");
            else seen_w = 1;
            for (size_t j = i + 1; j < n; j++) {
                u32 s1 = arr[i].off, e1 = s1 + arr[i].len;
                u32 s2 = arr[j].off, e2 = s2 + arr[j].len;
                CHECK(!(s1 < e2 && s2 < e1), "self overlap at 0x%x vs 0x%x", s1, s2);
            }
        }
    }

    if (fails == 0) {
        printf("ALL %d BIG6_HOME_V2 HOST UNIT TESTS PASSED (0 failures)!\n", checks);
        return 0;
    }
    printf("FAILED: %d checks failed.\n", fails);
    return 1;
}
