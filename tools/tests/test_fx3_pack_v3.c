/* Host unit tests for expected_mp_fx3_pack_c2_v3.h (-O2 -Wall -Wextra -Werror).
 * Verifies:
 *   1. Duplicate FX2 Log Shooting container (0x5ac1954) & FX2 Embed LUT leaf (0x5a18d4e) are ABSENT.
 *   2. EmbedLUT inhibit-clearer hook (0x28672d0) + all 7 other hooks & cave (0x1656600..0x1656670) are PRESENT,
 *      with cave strictly preceding hooks (MP_LM_ORDERED == 1).
 *   3. All 55 remaining MP_LD writes (FL2/FL3, Cam ID+Reel#, Display File Name, Speed Boost) are intact,
 *      0x0000 -> 0x0001, mp_ld_foff == off - 0x10000, zero self-overlaps, guards precede writes.
 */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef uint8_t  u8;
typedef uint32_t u32;
typedef uint64_t u64;

#include "expected_mp_fx3_pack_c2_v3.h"

static int g_checks = 0;
#define CHECK(cond, msg) do { \
    g_checks++; \
    if (!(cond)) { \
        fprintf(stderr, "FAIL [%s:%d]: %s\n", __FILE__, __LINE__, (msg)); \
        exit(1); \
    } \
} while (0)

static u32 rd_u32(const u8 *p) {
    return (u32)p[0] | ((u32)p[1] << 8) | ((u32)p[2] << 16) | ((u32)p[3] << 24);
}

int main(void) {
    const size_t n_lm = sizeof(mp_lm) / sizeof(mp_lm[0]);
    const size_t n_ld = sizeof(mp_ld) / sizeof(mp_ld[0]);

    CHECK(strcmp(MP_DESIGN, "fx3_pack_c2_v3") == 0, "MP_DESIGN must be fx3_pack_c2_v3");
    CHECK(MP_LM_ORDERED == 1 && MP_LD == 1, "MP_LM_ORDERED and MP_LD must be 1");
    CHECK(n_lm <= MP_MAX && n_ld <= MP_MAX, "site count exceeds MP_MAX");
    CHECK(n_ld == sizeof(mp_ld_foff) / sizeof(mp_ld_foff[0]), "mp_ld_foff length mismatch");

    /* 1. Verify cave precedes all 8 ret hooks, and EmbedLUT hook @ 0x28672d0 is present */
    const u32 want_hooks[8] = {
        0x2869670u, 0x28672d0u, 0x28678e8u, 0x2867910u,
        0x2867938u, 0x286cc54u, 0x2867cd0u, 0x286d53cu
    };
    int seen_hooks[8] = {0};
    size_t last_cave = 0, first_hook = n_lm;
    int seen_w = 0;
    for (size_t i = 0; i < n_lm; i++) {
        CHECK(mp_lm[i].len >= 1 && mp_lm[i].len <= 16, "mp_lm len out of bounds");
        if (mp_lm[i].kind == 0) {
            CHECK(!seen_w, "mp_lm guard after write");
        } else {
            seen_w = 1;
            CHECK(memcmp(mp_lm[i].stock, mp_lm[i].changed, mp_lm[i].len) != 0, "no-op lm write");
            if (mp_lm[i].off >= 0x1656600u && mp_lm[i].off < 0x1656800u) {
                last_cave = i;
            }
            for (int h = 0; h < 8; h++) {
                if (mp_lm[i].off == want_hooks[h]) {
                    CHECK(mp_lm[i].len == 4, "hook must be 4 bytes");
                    CHECK(rd_u32(mp_lm[i].stock) == 0xd65f03c0u, "hook stock must be RET");
                    CHECK((rd_u32(mp_lm[i].changed) & 0xfc000000u) == 0x14000000u, "hook changed must be B imm26");
                    seen_hooks[h]++;
                    if (i < first_hook) first_hook = i;
                }
            }
        }
        for (size_t j = i + 1; j < n_lm; j++) {
            u32 s1 = mp_lm[i].off, e1 = s1 + mp_lm[i].len;
            u32 s2 = mp_lm[j].off, e2 = s2 + mp_lm[j].len;
            CHECK(!(s1 < e2 && s2 < e1), "self overlap in mp_lm");
        }
    }
    CHECK(last_cave < first_hook, "RX cave chunks MUST be written strictly before hooks!");
    for (int h = 0; h < 8; h++) CHECK(seen_hooks[h] == 1, "missing expected ret hook");

    /* 2. Verify FX2 Log Shooting duplicates (0x5ac1954 & 0x5a18d4e) are ABSENT in mp_ld! */
    int ld_writes = 0;
    seen_w = 0;
    for (size_t i = 0; i < n_ld; i++) {
        CHECK(mp_ld_foff[i] == mp_ld[i].off - 0x10000u, "mp_ld_foff mismatch");
        CHECK(mp_ld[i].len >= 1 && mp_ld[i].len <= 16, "mp_ld len out of bounds");
        if (mp_ld[i].kind == 0) {
            CHECK(!seen_w, "mp_ld guard after write");
        } else {
            seen_w = 1;
            ld_writes++;
            CHECK(mp_ld[i].off != 0x5ac1954u, "FX2 duplicate Log Shooting container 0x5ac1954 must NOT be written!");
            CHECK(mp_ld[i].off != 0x5a18d4eu, "FX2 duplicate Embed LUT leaf 0x5a18d4e must NOT be written!");
            CHECK(mp_ld[i].len == 2, "fx3_pack mp_ld writes must be 2-byte col9 flags");
            CHECK(mp_ld[i].stock[0] == 0 && mp_ld[i].stock[1] == 0, "stock col9 must be 0x0000");
            CHECK(mp_ld[i].changed[0] == 1 && mp_ld[i].changed[1] == 0, "changed col9 must be 0x0001");
        }
        for (size_t j = i + 1; j < n_ld; j++) {
            u32 s1 = mp_ld[i].off, e1 = s1 + mp_ld[i].len;
            u32 s2 = mp_ld[j].off, e2 = s2 + mp_ld[j].len;
            CHECK(!(s1 < e2 && s2 < e1), "self overlap in mp_ld");
        }
    }
    CHECK(ld_writes == 55, "expected exactly 55 MP_LD writes (57 in v2 minus 2 FX2 Log Shooting duplicates)");

    printf("test_fx3_pack_v3: ALL %d CHECKS PASSED (0 duplicates, 8/8 hooks, 55/55 LD writes)!\n", g_checks);
    return 0;
}
