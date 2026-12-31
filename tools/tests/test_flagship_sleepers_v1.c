/*
 * test_flagship_sleepers_v1.c — Host unit tests (-O2 -Wall -Wextra -Werror) for flagship_sleepers_c2_v1
 *
 * Verifies against the freshly generated helper/expected_mp_flagship_sleepers_c2_v1.h:
 *   1. Structural header invariants (MP_LM_ORDERED==1, MP_LD==1, mp_av guards, MP_MAX bounds,
 *      guards precede writes, len in 1..16, stock!=changed, mp_ld_foff == off - 0x10000, 0 self-overlaps).
 *   2. Exclusive RX cave bounds [0x1654a00..0x1654b00) (strictly between rec_mag & swipe_clean_ui and
 *      < .rela.plt 0x1657de0), strict ordering (cave writes precede all ret branch hooks), ARM64
 *      branch decoding, 0 ADRP, and byte-exact 0x80-byte 0xA5 canary simulation of ALL 6 emitted stubs.
 *   3. Exact presence & masks of ALL 7 silicon-proven items (PP7/8/9, Gamma Disp Assist S-Log2,
 *      Release Lag r00/r01 ONLY, Power Zoom Speed Menu+Fn+CK, FTPES/SFTP, USB Auto MSC/MTP,
 *      Background Defocus CK 0x0516, Step Zoom CK 0x04fd).
 *   4. Strict exclusion of ALL unsafe/dead/stock/reserved sites (0x0145 r02 fatal abort @ 0x5a03332,
 *      0x043c r05 dup @ 0x59eb232, all 7 excluded brief candidates, reserved Wave 49 peer leaves,
 *      and peer RX caves / Custom Keys).
 */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef uint8_t  u8;
typedef uint32_t u32;
typedef uint64_t u64;

#include "expected_mp_flagship_sleepers_c2_v1.h"

#define CAVE_BASE_VA  0x1654a00u
#define CAVE_LIMIT_VA 0x1654b00u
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
        if (mp_lm[i].kind == 1u && mp_lm[i].off == va && mp_lm[i].len == len) {
            return (int)i;
        }
    }
    return -1;
}

static int find_ld_u16_unlock(u32 va) {
    const size_t n_ld = sizeof(mp_ld) / sizeof(mp_ld[0]);
    for (size_t i = 0; i < n_ld; i++) {
        if (mp_ld[i].kind == 1u && mp_ld[i].off == va && mp_ld[i].len == 2u &&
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
    CHECK(mp_av[0].off == 0x38f760u && mp_av[0].len == 16u && mp_av[0].kind == 0u, "mp_av[0] mismatch");
    CHECK(mp_av[1].off == 0x39180cu && mp_av[1].len == 16u && mp_av[1].kind == 0u, "mp_av[1] mismatch");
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

        /* Any write in the shared .rela.dyn cave region [0x1654000..0x1657de0) MUST stay inside [0x1654a00..0x1654b00)! */
        if (ranges_overlap(s, e, 0x1654000u, RELA_PLT_VA)) {
            CHECK(s >= CAVE_BASE_VA && e <= CAVE_LIMIT_VA,
                  "RX cave write escaped exclusive [0x1654a00..0x1654b00) bounds!");
            for (u32 k = 0; k < mp_lm[i].len; k++) {
                u32 idx = (s - CAVE_BASE_VA) + k;
                cave_buf[idx] = mp_lm[i].changed[k];
                cave_mask[idx] = 1u;
            }
            have_cave = 1;
            last_cave_idx = i;
        }

        if (mp_lm[i].len == 4u && rd_u32_le(mp_lm[i].stock) == 0xd65f03c0u) {
            if (i < first_hook_idx) first_hook_idx = i;
            n_hooks++;
        }
    }

    CHECK(n_hooks == 6, "expected exactly 6 st_acc ret -> b <stub> hooks");
    CHECK(have_cave == 1, "ret hook emitted without RX cave stubs");
    CHECK(last_cave_idx < first_hook_idx, "ALL RX cave writes must precede ALL ret branch hooks!");

    /* Expected exact cleared offsets per st_acc ret hook (including 0x0145 strictly NOT clearing +0x17!) */
    const struct { u32 ret_va; u32 bitmask; const char *name; } want_stubs[6] = {
        { 0x28696c0u, (1u << 0x1c) | (1u << 0x1d) | (1u << 0x1e), "0x01e3 PP7/8/9" },
        { 0x286cb3cu, (1u << 0x16),                                "0x041f Gamma Assist S-Log2" },
        { 0x2868270u, (1u << 0x14) | (1u << 0x15) | (1u << 0x16), "0x0145 Release Lag r00/r01 ONLY" },
        { 0x2868720u, (1u << 0x14) | (1u << 0x15) | (1u << 0x16) | (1u << 0x17), "0x016c Power Zoom Speed" },
        { 0x286d35cu, (1u << 0x17) | (1u << 0x18),                "0x047a FTPES/SFTP" },
        { 0x286ce84u, (1u << 0x17),                                "0x043c USB Auto MSC/MTP" },
    };

    int matched_stubs = 0;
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
        int saw_ret = 0;

        for (u32 step = 0; step < 16u; step++) {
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
            CHECK(imm >= 0x14u && imm + sz <= 0x20u,
                  "cave stub store outside verified inhibit range [0x14..0x20)");
            for (u32 k = 0; k < sz; k++) {
                canary[imm + k] = 0u;
            }
        }
        CHECK(saw_ret == 1, "cave stub did not terminate with ret");

        /* Verify exact byte-for-byte match against expected stub spec */
        int found_spec = 0;
        for (size_t s = 0; s < 6u; s++) {
            if (want_stubs[s].ret_va == hook_va) {
                found_spec = 1;
                matched_stubs++;
                for (u32 b = 0; b < 0x80u; b++) {
                    u8 expect = (b < 32u && (want_stubs[s].bitmask & (1u << b))) ? 0x00u : 0xa5u;
                    CHECK(canary[b] == expect, want_stubs[s].name);
                }
            }
        }
        CHECK(found_spec == 1, "unexpected ret hook address");
    }
    CHECK(matched_stubs == 6, "not all 6 expected st_acc stubs matched");
}

static void test_items_and_strict_exclusions(void) {
    /* 1. Verify all 7 HAITA byte writes (0x00 -> 0x01) */
    const u32 haita_vas[7] = {
        0x4b2d1cfu, 0x4b2d1d0u, 0x4b2d1d1u, /* HAITA[0x066d] PP7/PP8/PP9 */
        0x4b30149u,                         /* HAITA[0x07e6] Gamma Disp Assist S-Log2 */
        0x4b3204au, 0x4b3204bu,             /* HAITA[0x081a] FTPES / SFTP */
        0x4b2fa7au,                         /* HAITA[0x07fb] USB Auto MSC/MTP */
    };
    for (size_t k = 0; k < 7u; k++) {
        int idx = find_lm_write(haita_vas[k], 1u);
        CHECK(idx >= 0, "missing expected 1-byte HAITA unlock");
        CHECK(mp_lm[idx].stock[0] == 0x00u && mp_lm[idx].changed[0] == 0x01u, "HAITA write must be 00 -> 01");
    }

    /* 2. Verify all 3 Still+Movie Custom Keys (14 B) + Power Zoom Speed Still+Movie Fn Menu (2 B) */
    const u8 zero14[14] = {0};
    const u8 ck_sm[14]  = {1,1,0,0,0,1, 1,1,0,0,0,1, 0,0};
    const u32 ck_vas[3] = {
        0x3e4b0b2u, /* 0x016c Power Zoom Speed */
        0x3e525c2u, /* 0x0516 Background Defocus */
        0x3e4b1c2u, /* 0x04fd Step Zoom */
    };
    for (size_t k = 0; k < 3u; k++) {
        int idx = find_lm_write(ck_vas[k], 14u);
        CHECK(idx >= 0, "missing expected 14-byte Still+Movie Custom Key unlock");
        CHECK(memcmp(mp_lm[idx].stock, zero14, 14u) == 0, "CK stock must be 14 zero bytes");
        CHECK(memcmp(mp_lm[idx].changed, ck_sm, 14u) == 0, "CK mask must match CK_STILL_MOVIE_KEY");
    }
    int fn_idx = find_lm_write(0x3e1dce7u, 2u);
    CHECK(fn_idx >= 0 && mp_lm[fn_idx].stock[0] == 0u && mp_lm[fn_idx].stock[1] == 0u &&
          mp_lm[fn_idx].changed[0] == 1u && mp_lm[fn_idx].changed[1] == 1u,
          "missing 0x016c Power Zoom Speed Still+Movie Fn Menu unlock @ 0x3e1dce7");

    /* 3. Verify all 14 MP_LD 2-byte visibility unlocks */
    const u32 ld_vas[14] = {
        0x59b27f2u, 0x59b28aau, 0x59b2962u,              /* 0x01e3 PP7, PP8, PP9 */
        0x59f6f4au,                                      /* 0x041f Gamma Assist S-Log2 */
        0x5a5376eu, 0x5a031c2u, 0x5a0327au,              /* 0x0145 Release Lag leaf + r00 + r01 (NOT r02!) */
        0x59e4386u, 0x598f8c2u, 0x598f97au, 0x598fa32u,  /* 0x016c Power Zoom Speed leaf + r00/r01/r02 */
        0x5ac9182u, 0x5ac923au,                          /* 0x047a FTPES + SFTP */
        0x59eb00au,                                      /* 0x043c USB Auto MSC/MTP (NOT dup r05!) */
    };
    for (size_t k = 0; k < 14u; k++) {
        CHECK(find_ld_u16_unlock(ld_vas[k]) >= 0, "missing expected MP_LD visibility unlock");
    }

    /* 4. Strict exclusions: unsafe r02 abort, dup r05, all 7 excluded brief items, reserved leaves, peer caves */
    CHECK(find_ld_u16_unlock(0x5a03332u) < 0, "FATAL: 0x0145 r02 Auto/Off (abort) must NEVER be unlocked!");
    CHECK(find_ld_u16_unlock(0x59eb232u) < 0, "0x043c r05 Remote Shooting dup must NOT be unlocked!");

    const struct { u32 lo; u32 hi; const char *why; } forbid_lm[] = {
        { 0x1654800u, 0x1654a00u, "rec_mag RX cave" },
        { 0x1654c00u, 0x1657de0u, "peer RX caves (swipe_clean_ui..frontier_cinema)" },
        { 0x3e54978u, 0x3e54c30u, "main_control_c2_v2 Base ISO / ISO-EI CKs" },
        { 0x3e1f780u, 0x3e1f810u, "main_control_c2_v2 Base ISO / ISO-EI Fn" },
        { 0x3e123c0u, 0x3e12410u, "main_control_c2_v2 ISO/EI Custom Dial" },
        { 0x3e3bb64u, 0x3e3bc74u, "dead 0x04e8 Step Crop CK (0 hits)" },
        { 0x3e6e88cu, 0x3e6e99cu, "dead 0x01f0 AF Trk Spd CK (0 hits)" },
        { 0x28678e8u, 0x28678ecu, "fx3_pack 0x0d9 ret hook" },
        { 0x286c894u, 0x286c898u, "cinema_pro_pack 0x408 ret hook" },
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
        { 0x5a03300u, 0x5a033b8u, "0x0145 r02 Auto/Off fatal abort" },
        { 0x59eb200u, 0x59eb2b8u, "0x043c r05 Remote Shooting dup" },
        { 0x5a22080u, 0x5a22138u, "0x03bc Focus Ring Rotate dead stub" },
        { 0x59f91d0u, 0x59f9288u, "0x00b1 Step Crop Shooting dead stub" },
        { 0x5a2fea0u, 0x5a2ff58u, "0x00b2 Step Crop Shoot. Limit dead stub" },
        { 0x5acf3b0u, 0x5acf468u, "0x01f0 AF Trk for Spd Chng dead stub" },
        { 0x5af3f68u, 0x5af4020u, "0x05a6 Recall AF Trk Spd dead stub" },
        { 0x5af5eb8u, 0x5af5f70u, "0x012e Shutter Type Interval stock dup" },
        { 0x5a27528u, 0x5a275e0u, "0x0148 Anti-flicker Shoot. stock dup" },
        { 0x5a52ef0u, 0x5a52fa8u, "0x0156 Mic Directivity CP fatal abort" },
        { 0x5a04720u, 0x5a047d8u, "reserved film_recipes leaf" },
        { 0x5ae4a10u, 0x5ae4ac8u, "reserved w49-hdmi-raw leaf" },
        { 0x5a8d7f8u, 0x5a8d8b0u, "reserved w49-cache-rec-audio leaf" },
        { 0x5a44108u, 0x5a441c0u, "reserved w49-split-lut-motion leaf" },
        { 0x599e768u, 0x599eb00u, "dsqmenu_c2_v1 .data range 1" },
        { 0x59ab578u, 0x59ab788u, "dsqmenu_c2_v1 .data range 2" },
        { 0x5a10c08u, 0x5a10cb8u, "dsqmenu_c2_v1 .data range 3" },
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
    test_items_and_strict_exclusions();
    printf("test_flagship_sleepers_v1: ALL %d CHECKS PASSED (0 failures)\n", g_checks);
    return 0;
}
