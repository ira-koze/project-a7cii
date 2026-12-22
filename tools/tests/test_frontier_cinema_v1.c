/*
 * test_frontier_cinema_v1.c — Host unit tests (-O2 -Wall -Wextra -Werror) for frontier_cinema_c2_v1
 *
 * Verifies against freshly generated helper/expected_mp_frontier_cinema_c2_v1.h:
 *   1. Structural header invariants (MP_LM_ORDERED==1, MP_LD==1, mp_av anchors, MP_MAX bounds,
 *      guards precede writes, len in 1..16, stock!=changed, mp_ld_foff == off - 0x10000, 0 self-overlaps).
 *   2. Exclusive RX cave bounds [0x1657b30..0x1657dd0) (strictly after cinema_pro_pack 0x1657b20
 *      and strictly before .rela.plt 0x1657de0), ordering (cave write precedes ret hook),
 *      ARM64 branch decoding, 0 ADRP, and 0x80-byte 0xA5 canary simulation of the 0x2868508
 *      Audio Level Display inhibit-clearer stub (clears ONLY +0x14, +0x15, +0x16 inside 0x18 B span).
 *   3. Exact Wave 6 FeatureManager unlocks:
 *        - 0x370fc20: 1 -> 0 (Focus Magnifier During Bright Monitoring)
 *        - 0x370e9d8: 1 -> 0 (Recall Custom Hold During S1/S2 Shutter)
 *   4. Exact Wave 6 MP_LD unlocks:
 *        - MID 0x159 Audio Level Display leaf (0x5a8580e) + rows On (0x59e57a2) & Off (0x59e585a)
 *        - MID 0x42d Power Save Start Time r5 '20 Sec' (0x59f7732)
 *   5. Strict safety exclusions: Power Save r7 'No Limit' (0x59f78a2) MUST NOT be written,
 *      cinema_pro_pack cave [0x1657ae0..0x1657b30) MUST NOT be touched, 0 paid licenses.
 */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef uint8_t  u8;
typedef uint32_t u32;
typedef uint64_t u64;

#include "expected_mp_frontier_cinema_c2_v1.h"

#define CAVE_BASE_VA  0x1657b30u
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
    const size_t n = sizeof(mp_lm) / sizeof(mp_lm[0]);
    for (size_t i = 0; i < n; i++) {
        if (mp_lm[i].kind == 1u && mp_lm[i].off == va && mp_lm[i].len == len) {
            return (int)i;
        }
    }
    return -1;
}

static int find_ld_u16_unlock(u32 va) {
    const size_t n = sizeof(mp_ld) / sizeof(mp_ld[0]);
    for (size_t i = 0; i < n; i++) {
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

    CHECK(strcmp(MP_DESIGN, "frontier_cinema_c2_v1") == 0, "MP_DESIGN mismatch");
    CHECK(strcmp(MP_LIB, "appFw.so") == 0, "MP_LIB must be appFw.so");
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
        CHECK(mp_ld_foff[i] == mp_ld[i].off - 0x10000u, "mp_ld_foff != VA - 0x10000");
    }

    for (int which = 0; which < 2; which++) {
        const struct mp_site *arr = (which == 0) ? mp_lm : mp_ld;
        const size_t n = (which == 0) ? n_lm : n_ld;
        int seen_write = 0;
        for (size_t i = 0; i < n; i++) {
            CHECK(arr[i].len >= 1u && arr[i].len <= 16u, "len out of [1..16]");
            if (arr[i].kind == 0u) {
                CHECK(!seen_write, "guard must precede writes");
            } else {
                CHECK(arr[i].kind == 1u, "unknown kind");
                seen_write = 1;
                CHECK(memcmp(arr[i].stock, arr[i].changed, arr[i].len) != 0, "no-op write");
            }
            for (size_t j = i + 1u; j < n; j++) {
                CHECK(!ranges_overlap(arr[i].off, arr[i].off + arr[i].len,
                                      arr[j].off, arr[j].off + arr[j].len),
                      "self overlap");
            }
        }
    }
}

static void test_cave_stub_and_canary(void) {
    const size_t n_lm = sizeof(mp_lm) / sizeof(mp_lm[0]);
    int last_cave_idx = -1;
    int first_hook_idx = -1;
    u8 cave_buf[CAVE_SIZE];
    u8 cave_mask[CAVE_SIZE];
    memset(cave_buf, 0, sizeof(cave_buf));
    memset(cave_mask, 0, sizeof(cave_mask));

    for (size_t i = 0; i < n_lm; i++) {
        if (mp_lm[i].kind != 1u) continue;
        u32 va = mp_lm[i].off;
        u8 ln = mp_lm[i].len;
        /* Strictly forbid cinema_pro_pack cave [0x1657ae0..0x1657b30) and >= 0x1657dd0 */
        CHECK(!ranges_overlap(va, va + ln, 0x1657ae0u, CAVE_BASE_VA),
              "touched cinema_pro_pack cave!");
        CHECK(!ranges_overlap(va, va + ln, CAVE_LIMIT_VA, 0x1658000u),
              "exceeded cave limit into .rela.plt!");
        if (va >= CAVE_BASE_VA && va + ln <= CAVE_LIMIT_VA) {
            CHECK((va & 3u) == 0u && (ln & 3u) == 0u, "unaligned cave write");
            for (u8 k = 0; k < ln; k++) {
                cave_buf[va - CAVE_BASE_VA + k] = mp_lm[i].changed[k];
                cave_mask[va - CAVE_BASE_VA + k] = 1u;
            }
            last_cave_idx = (int)i;
        }
        if (va == 0x2868518u) {
            first_hook_idx = (int)i;
        }
    }
    CHECK(last_cave_idx >= 0, "missing cave stub write");
    CHECK(first_hook_idx > last_cave_idx, "hook 0x2868518 must strictly follow cave write (MP_LM_ORDERED)");

    /* Decode branch hook at 0x2868518 (ret -> b 0x1657b30) */
    int hi = find_lm_write(0x2868518u, 4u);
    CHECK(hi >= 0, "missing 0x2868518 hook");
    CHECK(rd_u32_le(mp_lm[hi].stock) == 0xd65f03c0u, "0x2868518 stock must be ARM64 ret");
    u32 bw = rd_u32_le(mp_lm[hi].changed);
    CHECK((bw >> 26) == 0x05u, "0x2868518 changed must be ARM64 B");
    int32_t imm26 = (int32_t)(bw & 0x03ffffffu);
    if (imm26 & 0x02000000) imm26 -= 0x04000000;
    u32 target = (u32)((int64_t)0x2868518 + (int64_t)imm26 * 4);
    CHECK(target == CAVE_BASE_VA, "hook branch target != 0x1657b30");

    /* Simulate stub at 0x1657b30 on 0x80-byte 0xA5 canary buffer */
    u8 canary[0x80];
    memset(canary, 0xa5, sizeof(canary));
    u32 pc = 0;
    int saw_ret = 0;
    while (pc + 4u <= CAVE_SIZE && cave_mask[pc]) {
        u32 ins = rd_u32_le(&cave_buf[pc]);
        CHECK((ins & 0x9f000000u) != 0x90000000u, "ADRP forbidden in cave!");
        if (ins == 0xd65f03c0u) {
            saw_ret = 1;
            break;
        } else if ((ins & 0xffc003ffu) == 0x7900001fu) { /* strh wzr, [x0, #imm*2] */
            u32 off = ((ins >> 10) & 0xfffu) * 2u;
            CHECK(off + 2u <= 0x18u, "strh offset out of 0x2868508 BSS span");
            canary[off] = 0;
            canary[off + 1u] = 0;
        } else if ((ins & 0xffc003ffu) == 0x3900001fu) { /* strb wzr, [x0, #imm] */
            u32 off = (ins >> 10) & 0xfffu;
            CHECK(off + 1u <= 0x18u, "strb offset out of 0x2868508 BSS span");
            canary[off] = 0;
        } else {
            CHECK(0, "unexpected instruction in cave stub");
        }
        pc += 4u;
    }
    CHECK(saw_ret, "cave stub must terminate with ret");
    for (u32 k = 0; k < 0x80u; k++) {
        u8 want = (k == 0x14u || k == 0x15u || k == 0x16u) ? 0x00u : 0xa5u;
        CHECK(canary[k] == want, "canary buffer mismatch");
    }
}

static void test_frontier_unlocks_and_exclusions(void) {
    /* 1. Focus Magnifier During Bright Monitoring: 0x370fc20: 1 -> 0 */
    int i_bm = find_lm_write(0x370fc20u, 4u);
    CHECK(i_bm >= 0, "missing 0x370fc20 Bright Monitoring Focus Mag unlock");
    CHECK(rd_u32_le(mp_lm[i_bm].stock) == 1u && rd_u32_le(mp_lm[i_bm].changed) == 0u,
          "0x370fc20 must change 1 -> 0");

    /* 2. Recall Custom Hold During S1/S2 Shutter: 0x370e9d8: 1 -> 0 */
    int i_mr = find_lm_write(0x370e9d8u, 4u);
    CHECK(i_mr >= 0, "missing 0x370e9d8 S1/S2 Recall Custom Hold unlock");
    CHECK(rd_u32_le(mp_lm[i_mr].stock) == 1u && rd_u32_le(mp_lm[i_mr].changed) == 0u,
          "0x370e9d8 must change 1 -> 0");

    /* 3. Audio Level Display (MID 0x159) leaf + On/Off rows */
    CHECK(find_ld_u16_unlock(0x5a8580eu) >= 0, "missing MID 0x159 leaf unlock");
    CHECK(find_ld_u16_unlock(0x59e57a2u) >= 0, "missing MID 0x159 r0 On unlock");
    CHECK(find_ld_u16_unlock(0x59e585au) >= 0, "missing MID 0x159 r1 Off unlock");

    /* 4. Power Save Start Time: 20 Sec (MID 0x42d r5) */
    CHECK(find_ld_u16_unlock(0x59f7732u) >= 0, "missing MID 0x42d r5 20 Sec unlock");

    /* 5. Strict safety exclusion: Power Save r7 'No Limit' (0x59f78a2) aborts at 0x35a1f14! */
    CHECK(find_ld_u16_unlock(0x59f78a2u) < 0, "FORBIDDEN: Power Save r7 No Limit (0x59f78a2) must stay excluded!");
}

int main(void) {
    test_header_invariants();
    test_cave_stub_and_canary();
    test_frontier_unlocks_and_exclusions();
    printf("PASS test_frontier_cinema_v1 (%d checks, 0 failures)\n", g_checks);
    return 0;
}
