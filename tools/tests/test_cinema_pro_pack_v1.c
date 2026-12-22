/*
 * test_cinema_pro_pack_v1.c — Host unit tests (-O2 -Wall -Wextra -Werror) for cinema_pro_pack_c2_v1
 *
 * Verifies against the freshly generated helper/expected_mp_cinema_pro_pack_c2_v1.h:
 *   1. Structural header invariants (MP_LM_ORDERED==1, MP_LD==1, mp_av guards, MP_MAX bounds,
 *      guards precede writes, len in 1..16, stock!=changed, mp_ld_foff == off - 0x10000, 0 self-overlaps).
 *   2. Exclusive RX cave bounds [0x1657ae0..0x1657dd0) (strictly < .rela.plt 0x1657de0), ordering
 *      (cave writes strictly precede all ret branch hooks), ARM64 branch decoding, 0 ADRP, and
 *      byte-exact 0x80-byte 0xA5 canary simulation of EVERY emitted inhibit-clearer stub.
 *   3. Core Wave 5 Custom Key 14-byte column masks, all 25 Playback Fn Menu (+0x21) items,
 *      S&Q Movie Fn items, Follow Movie Fn item, and Custom Dial Flash Comp. (0x1cc @ 0x3e127b9).
 *   4. Core Wave 5 MP_LD unlocks (MID 0x0d9 r1 Cam ID + Reel# @ 0x5a4718a + 12 Playback Fn Menu
 *      leaves 0x3a2..0x3ad) and strict forbidden-address exclusions (fx3_pack 0x28678e8, dsqmenu
 *      0x414 CK 0x3ea9ef4 & .data ranges, dead 0x583/0x585, big6_pro & main_control sites).
 */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef uint8_t  u8;
typedef uint32_t u32;
typedef uint64_t u64;

#include "expected_mp_cinema_pro_pack_c2_v1.h"

#define CAVE_BASE_VA  0x1657ae0u
#define CAVE_LIMIT_VA 0x1657dd0u
#define CAVE_SIZE     (CAVE_LIMIT_VA - CAVE_BASE_VA)
#define RELA_PLT_VA   0x1657de0u

static int g_checks = 0;

#define CHECK(cond, msg) do { \
    g_checks++; \
    if (!(cond)) { \
        fprintf(stderr, "FAIL [%s:%d]: %s\n", __FILE__, __LINE__, (msg)); \
        exit(1); \
    } \
} while (0)

static u32 rd_u32_le(const u8 *p) {
    return (u32)p[0] | ((u32)p[1] << 8) | ((u32)p[2] << 16) | ((u32)p[3] << 24);
}

static int ranges_overlap(u32 s1, u32 e1, u32 s2, u32 e2) {
    return (s1 < e2) && (s2 < e1);
}

static int find_lm_write(u32 va, u8 len) {
    const size_t n_lm = sizeof(mp_lm) / sizeof(mp_lm[0]);
    for (size_t i = 0; i < n_lm; i++) {
        if (mp_lm[i].kind == 1 && mp_lm[i].off == va && mp_lm[i].len == len) {
            return (int)i;
        }
    }
    return -1;
}

static int find_ld_u16_unlock(u32 va) {
    const size_t n_ld = sizeof(mp_ld) / sizeof(mp_ld[0]);
    for (size_t i = 0; i < n_ld; i++) {
        if (mp_ld[i].kind == 1 && mp_ld[i].off == va && mp_ld[i].len == 2 &&
            mp_ld[i].stock[0] == 0x00u && mp_ld[i].stock[1] == 0x00u &&
            mp_ld[i].changed[0] == 0x01u && mp_ld[i].changed[1] == 0x00u) {
            return (int)i;
        }
    }
    return -1;
}

static void test_header_invariants(void) {
    const size_t n_av = sizeof(mp_av) / sizeof(mp_av[0]);
    const size_t n_lm = sizeof(mp_lm) / sizeof(mp_lm[0]);
    const size_t n_ld = sizeof(mp_ld) / sizeof(mp_ld[0]);
    const size_t n_foff = sizeof(mp_ld_foff) / sizeof(mp_ld_foff[0]);

    CHECK(MP_LM_ORDERED == 1, "MP_LM_ORDERED must be 1");
    CHECK(MP_LD == 1, "MP_LD must be 1");
    CHECK(MP_AV_FIRST == 0x38f000UL, "MP_AV_FIRST mismatch");
    CHECK(MP_AV_BYTES == 0x3000UL, "MP_AV_BYTES mismatch");
    CHECK(n_av == 2u, "expected 2 mp_av anchor guards");
    CHECK(mp_av[0].off == 0x38f760u && mp_av[0].len == 16u && mp_av[0].kind == 0u, "mp_av[0] guard mismatch");
    CHECK(mp_av[1].off == 0x39180cu && mp_av[1].len == 16u && mp_av[1].kind == 0u, "mp_av[1] guard mismatch");
    CHECK(n_lm <= (size_t)MP_MAX && n_ld <= (size_t)MP_MAX, "site count exceeds MP_MAX");
    CHECK(n_ld == n_foff, "mp_ld_foff length mismatch");
    CHECK(CAVE_LIMIT_VA < RELA_PLT_VA, "cave limit must stay strictly before .rela.plt");

    for (size_t i = 0; i < n_ld; i++) {
        CHECK(mp_ld_foff[i] == mp_ld[i].off - 0x10000u, "mp_ld_foff must equal VA - 0x10000");
    }

    for (int which = 0; which < 2; which++) {
        const struct mp_site *arr = (which == 0) ? mp_lm : mp_ld;
        const size_t n = (which == 0) ? n_lm : n_ld;
        int seen_write = 0;
        for (size_t i = 0; i < n; i++) {
            CHECK(arr[i].len >= 1u && arr[i].len <= 16u, "site len out of [1..16]");
            if (arr[i].kind == 0u) {
                CHECK(!seen_write, "guard must appear before writes");
            } else {
                CHECK(arr[i].kind == 1u, "unknown site kind");
                seen_write = 1;
                CHECK(memcmp(arr[i].stock, arr[i].changed, arr[i].len) != 0, "no-op write");
            }
            for (size_t j = i + 1u; j < n; j++) {
                CHECK(!ranges_overlap(arr[i].off, arr[i].off + arr[i].len,
                                      arr[j].off, arr[j].off + arr[j].len),
                      "self byte-range overlap detected");
            }
        }
    }
}

static void test_cave_and_arm64_stubs(void) {
    const size_t n_lm = sizeof(mp_lm) / sizeof(mp_lm[0]);
    u8 cave_buf[CAVE_SIZE];
    u8 cave_mask[CAVE_SIZE];
    memset(cave_buf, 0, sizeof(cave_buf));
    memset(cave_mask, 0, sizeof(cave_mask));

    size_t last_cave_idx = 0;
    int have_cave = 0;
    size_t first_hook_idx = n_lm;
    int n_hooks = 0;

    for (size_t i = 0; i < n_lm; i++) {
        if (mp_lm[i].kind != 1u) continue;
        u32 s = mp_lm[i].off;
        u32 e = s + mp_lm[i].len;

        /* Any write in the shared RX cave region [0x1656000..0x1657de0) MUST be strictly in our exclusive cave! */
        if (ranges_overlap(s, e, 0x1656000u, RELA_PLT_VA)) {
            CHECK(s >= CAVE_BASE_VA && e <= CAVE_LIMIT_VA,
                  "RX cave write escaped exclusive [0x1657ae0..0x1657dd0) bounds!");
            for (u32 k = 0; k < mp_lm[i].len; k++) {
                u32 idx = (s - CAVE_BASE_VA) + k;
                cave_buf[idx] = mp_lm[i].changed[k];
                cave_mask[idx] = 1u;
            }
            have_cave = 1;
            last_cave_idx = i;
        }

        /* Detect ret -> b <stub> hooks */
        if (mp_lm[i].len == 4u && rd_u32_le(mp_lm[i].stock) == 0xd65f03c0u) {
            if (i < first_hook_idx) first_hook_idx = i;
            n_hooks++;
        }
    }

    if (n_hooks > 0) {
        CHECK(have_cave == 1, "ret hook emitted without RX cave stubs");
        CHECK(last_cave_idx < first_hook_idx, "ALL RX cave writes must precede ALL ret branch hooks!");
    }

    /* Decode & simulate EVERY emitted ret -> b <stub> hook on a 0x80-byte 0xA5 canary buffer! */
    for (size_t i = 0; i < n_lm; i++) {
        if (mp_lm[i].kind != 1u || mp_lm[i].len != 4u) continue;
        if (rd_u32_le(mp_lm[i].stock) != 0xd65f03c0u) continue;

        u32 hook_va = mp_lm[i].off;
        u32 br_insn = rd_u32_le(mp_lm[i].changed);
        CHECK((br_insn & 0xfc000000u) == 0x14000000u, "ret hook must be ARM64 unconditional b");

        int32_t imm26 = (int32_t)(br_insn & 0x03ffffffu);
        if (imm26 & 0x02000000) imm26 -= 0x04000000;
        int64_t tgt64 = (int64_t)hook_va + ((int64_t)imm26 * 4);
        CHECK(tgt64 >= (int64_t)CAVE_BASE_VA && tgt64 < (int64_t)CAVE_LIMIT_VA,
              "ret hook branch target outside exclusive RX cave!");
        u32 tgt = (u32)tgt64;
        CHECK((tgt & 3u) == 0u, "stub target must be 4-byte aligned");

        u8 canary[0x80];
        memset(canary, 0xa5, sizeof(canary));
        int cleared_bytes = 0;
        int saw_ret = 0;

        for (u32 step = 0; step < 32u; step++) {
            u32 pc_off = (tgt - CAVE_BASE_VA) + step * 4u;
            CHECK(pc_off + 4u <= CAVE_SIZE, "stub ran past cave limit");
            CHECK(cave_mask[pc_off] && cave_mask[pc_off + 1u] &&
                  cave_mask[pc_off + 2u] && cave_mask[pc_off + 3u],
                  "stub executes unwritten cave bytes");
            u32 w = rd_u32_le(&cave_buf[pc_off]);
            CHECK((w & 0x9f000000u) != 0x90000000u, "ADRP instruction forbidden in RX cave!");

            if (w == 0xd65f03c0u) {
                saw_ret = 1;
                break;
            }
            u32 imm = 0, sz = 0;
            if ((w & 0xffc003ffu) == 0x3900001fu) {
                imm = (w >> 10) & 0xfffu;
                sz = 1u;
            } else if ((w & 0xffc003ffu) == 0x7900001fu) {
                imm = ((w >> 10) & 0xfffu) * 2u;
                sz = 2u;
            } else if ((w & 0xffc003ffu) == 0xb900001fu) {
                imm = ((w >> 10) & 0xfffu) * 4u;
                sz = 4u;
            } else if ((w & 0xffc003ffu) == 0xf900001fu) {
                imm = ((w >> 10) & 0xfffu) * 8u;
                sz = 8u;
            } else {
                CHECK(0, "unexpected non-zero-store instruction in cave stub");
            }
            CHECK(imm >= 0x14u && imm + sz <= sizeof(canary),
                  "cave stub store outside safe inhibit range [0x14..0x80)");
            for (u32 k = 0; k < sz; k++) {
                canary[imm + k] = 0u;
                cleared_bytes++;
            }
        }
        CHECK(saw_ret == 1, "cave stub did not terminate with ret");
        CHECK(cleared_bytes >= 1, "cave stub cleared 0 inhibit bytes");
        for (u32 b = 0; b < 0x14u; b++) {
            CHECK(canary[b] == 0xa5u, "cave stub corrupted header bytes [0x00..0x13]!");
        }
    }
}

static void test_core_custom_keys_fn_dial(void) {
    const u8 zero14[14]      = {0};
    const u8 ck_pb[14]       = {0,0,0,0,0,0, 0,0,0,0,0,0, 1,1};
    const u8 ck_movie[14]    = {0,0,0,0,0,0, 1,1,0,0,0,1, 0,0};
    const u8 ck_st_hold[14]  = {1,0,0,0,0,1, 0,0,0,0,0,0, 0,0};
    const u8 ck_still[14]    = {1,1,0,0,0,1, 0,0,0,0,0,0, 0,0};
    const u8 ck_sm[14]       = {1,1,0,0,0,1, 1,1,0,0,0,1, 0,0};
    const u8 ck_all_smp[14]  = {1,1,0,0,0,1, 1,1,0,0,0,1, 1,1};
    const u8 ck_follow_m[14] = {1,1,1,0,1,1, 0,0,0,0,0,0, 0,0};

    struct { u32 va; const u8 *want; const char *name; } core_cks[] = {
        {0x3ea30c6u, ck_pb,       "0x594 Playback Function Menu"},
        {0x3e54d2au, ck_movie,    "0x1b9 Av Auto/Manual Switch"},
        {0x3e54f4au, ck_movie,    "0x1ba Tv Auto/Manual Switch"},
        {0x3e5516au, ck_movie,    "0x1bb ISO Auto/Manual Set"},
        {0x3e42216u, ck_st_hold,  "0x582 Speed Boost w/ Hold"},
        {0x3e42436u, ck_still,    "0x584 Speed Boost Toggle"},
        {0x3eabb22u, ck_sm,       "0x572 Monitor Brightness"},
        {0x3eabc32u, ck_all_smp,  "0x571 Switch Monitor Flip Disp"},
        {0x3e706dau, ck_st_hold,  "0x53d Tracking On"},
        {0x3e728e6u, ck_sm,       "0x554 Sbj Recog Frm Disp"},
        {0x3ea2ea6u, ck_follow_m, "0x567 Follow Custom (Movie)"},
    };
    for (size_t k = 0; k < sizeof(core_cks) / sizeof(core_cks[0]); k++) {
        int idx = find_lm_write(core_cks[k].va, 14u);
        CHECK(idx >= 0, core_cks[k].name);
        CHECK(memcmp(mp_lm[idx].stock, zero14, 14u) == 0, "CK stock must be 14 zero bytes");
        CHECK(memcmp(mp_lm[idx].changed, core_cks[k].want, 14u) == 0, "CK 14-byte column mask mismatch");
    }

    /* Verify all 25 Playback Fn Menu (+0x21) items + Follow Movie Fn + S&Q Movie Fn */
    const u32 fn1_vas[28] = {
        0x3e2ae8du, 0x3e2aecdu, 0x3e2b519u, 0x3e2b559u, 0x3e2b599u,
        0x3e2f75du, 0x3e2fda9u, 0x3e34c05u, 0x3e34c45u, 0x3e35251u,
        0x3e3591du, 0x3e3595du, 0x3e3599du, 0x3e359ddu, 0x3e35a1du,
        0x3e365f5u, 0x3e36635u, 0x3e36675u, 0x3e366b5u, 0x3e36c81u,
        0x3e36cc1u, 0x3e36d01u, 0x3e36d41u, 0x3e36d81u, 0x3e36dc1u,
        0x3e2f71bu, /* 0x597 Follow Movie Fnct Menu (Still +0x1f) */
        0x3e1a4bcu, /* 0x4e1 S&Q Rec Frame Rate (Movie +0x20) */
        0x3e1a4fcu, /* 0x056 S&Q Frame Rate (Movie +0x20) */
    };
    for (size_t k = 0; k < sizeof(fn1_vas) / sizeof(fn1_vas[0]); k++) {
        int idx = find_lm_write(fn1_vas[k], 1u);
        CHECK(idx >= 0, "missing expected 1-byte Fn Menu unlock");
        CHECK(mp_lm[idx].stock[0] == 0x00u && mp_lm[idx].changed[0] == 0x01u, "Fn Menu write must be 0x00 -> 0x01");
    }

    /* Verify Custom Dial 0x1cc Flash Comp. @ 0x3e127b9 */
    const u8 dial_zero[5] = {0, 0, 0, 0, 0};
    const u8 dial_want[5] = {1, 1, 1, 0, 0};
    int didx = find_lm_write(0x3e127b9u, 5u);
    CHECK(didx >= 0, "missing 0x1cc Flash Comp. Custom Dial write @ 0x3e127b9");
    CHECK(memcmp(mp_lm[didx].stock, dial_zero, 5u) == 0, "Flash Comp. Custom Dial stock must be 00*5");
    CHECK(memcmp(mp_lm[didx].changed, dial_want, 5u) == 0, "Flash Comp. Custom Dial mask must be 01 01 01 00 00");
}

static void test_core_mp_ld_and_exclusions(void) {
    /* 1. MID 0x0d9 Row 1 (Cam ID + Reel#) @ 0x5a4718a */
    CHECK(find_ld_u16_unlock(0x5a4718au) >= 0, "missing MID 0x0d9 Row 1 (Cam ID + Reel#) @ 0x5a4718a");

    /* 2. Playback Fn Menu Settings container (0x5aaedd0 + 0x4c = 0x5aaee1c) + all 12 leaves 0x3a2..0x3ad */
    CHECK(find_ld_u16_unlock(0x5aaee1cu) >= 0, "missing Playback Fn Menu Settings container @ 0x5aaee1c");
    const u32 pb_leaf_vis[12] = {
        0x5ad022eu, 0x5ad02eeu, 0x5ad03aeu, 0x5ad046eu, 0x5ad052eu, 0x5ad05eeu,
        0x5acfdaeu, 0x5acfe6eu, 0x5acff2eu, 0x5acffeeu, 0x5ad00aeu, 0x5ad016eu,
    };
    for (size_t k = 0; k < 12u; k++) {
        CHECK(find_ld_u16_unlock(pb_leaf_vis[k]) >= 0, "missing Playback Fn Menu leaf visibility unlock");
    }

    /* 3. Verified live sleepers: 0x40e r2 Auto:2 (0x59f8592; never dup r1 Auto:1 @ 0x59f84da) + 0x414 Fn (0x3e303f3) */
    CHECK(find_ld_u16_unlock(0x59f8592u) >= 0, "missing MID 0x40e Row 2 (Select Finder/Monitor: Auto: 2) @ 0x59f8592");
    CHECK(find_ld_u16_unlock(0x59f84dau) < 0,  "redundant MID 0x40e Row 1 (Auto: 1) must NOT be unlocked");
    int vf_fn = find_lm_write(0x3e303f3u, 2u);
    CHECK(vf_fn >= 0 && mp_lm[vf_fn].changed[0] == 1u && mp_lm[vf_fn].changed[1] == 1u,
          "missing MID 0x414 Viewfinder Magnifi. Fn T4/G2 #1 @ 0x3e303f3");

    /* 4. Strict forbidden-address exclusions across EVERY mp_lm & mp_ld write */
    const struct { u32 lo; u32 hi; const char *why; } forbid_lm[] = {
        {0x28678e8u, 0x28678ecu, "fx3_pack_c2_v2 owns 0x0d9 st_acc ret @ 0x28678e8"},
        {0x3ea9ef4u, 0x3eaa004u, "dsqmenu_c2_v1 owns 0x414 CK events 0x021600a4/05"},
        {0x3e422a4u, 0x3e423b4u, "dead 0x583 Speed Boost Hold dup (0 event hits)"},
        {0x3e424c4u, 0x3e425d4u, "dead 0x585 Speed Boost Toggle dup (0 event hits)"},
        {0x3ea2b76u, 0x3ea2b84u, "big6_pro_c2_v1 owns HOME CK @ 0x3ea2b76"},
        {0x3e6eb2eu, 0x3e6ef7cu, "big6_pro_c2_v1 owns Preset Focus/Zoom 1..5 CKs"},
        {0x3eaf8dau, 0x3eaf8e8u, "big6_pro_c2_v1 owns Audio Signal Vol CK"},
        {0x3e310cbu, 0x3e310cdu, "big6_pro_c2_v1 owns T4/G4 #0 Fn"},
        {0x3e311cdu, 0x3e3124eu, "big6_pro_c2_v1 owns T4/G4 #4..#6 PB Fn"},
        {0x3e303b3u, 0x3e303b5u, "big6_pro_c2_v1 owns T4/G2 #0 Fn"},
        {0x3e30473u, 0x3e304f6u, "big6_pro_c2_v1 owns T4/G2 #3..#5 Fn"},
        {0x3e30390u, 0x3e30394u, "big6_pro_c2_v1 owns T4/G2 count"},
        {0x3e25940u, 0x3e25944u, "big6_pro_c2_v1 owns T2/G2 count"},
        {0x3e54204u, 0x3e54208u, "main_control_c2_v1 owns CK T1/G0 count"},
        {0x3e549fau, 0x3e54a08u, "main_control_c2_v1 owns ISO/EI CK"},
        {0x3e54c1au, 0x3e54c28u, "main_control_c2_v1 owns Base ISO Switch CK"},
        {0x3e55b88u, 0x3e55c18u, "main_control_c2_v1 owns Shutter Mode CK #24"},
        {0x3e123f9u, 0x3e123feu, "main_control_c2_v1 owns ISO/EI Custom Dial"},
    };
    const size_t n_lm = sizeof(mp_lm) / sizeof(mp_lm[0]);
    for (size_t i = 0; i < n_lm; i++) {
        if (mp_lm[i].kind != 1u) continue;
        u32 s = mp_lm[i].off, e = s + mp_lm[i].len;
        for (size_t f = 0; f < sizeof(forbid_lm) / sizeof(forbid_lm[0]); f++) {
            CHECK(!ranges_overlap(s, e, forbid_lm[f].lo, forbid_lm[f].hi), forbid_lm[f].why);
        }
    }

    const struct { u32 lo; u32 hi; const char *why; } forbid_ld[] = {
        {0x599e768u, 0x599eb00u, "dsqmenu_c2_v1 .data range 1"},
        {0x59ab578u, 0x59ab788u, "dsqmenu_c2_v1 .data range 2"},
        {0x5a10c08u, 0x5a10cb8u, "dsqmenu_c2_v1 .data range 3"},
    };
    const size_t n_ld = sizeof(mp_ld) / sizeof(mp_ld[0]);
    for (size_t i = 0; i < n_ld; i++) {
        if (mp_ld[i].kind != 1u) continue;
        u32 s = mp_ld[i].off, e = s + mp_ld[i].len;
        for (size_t f = 0; f < sizeof(forbid_ld) / sizeof(forbid_ld[0]); f++) {
            CHECK(!ranges_overlap(s, e, forbid_ld[f].lo, forbid_ld[f].hi), forbid_ld[f].why);
        }
    }
}

int main(void) {
    test_header_invariants();
    test_cave_and_arm64_stubs();
    test_core_custom_keys_fn_dial();
    test_core_mp_ld_and_exclusions();
    printf("test_cinema_pro_pack_v1: ALL %d CHECKS PASSED (0 failures)\n", g_checks);
    return 0;
}
