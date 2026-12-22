/*
 * test_bitrate_4k_pro_v1.c — Host unit tests (-O2 -Wall -Wextra -Werror) for bitrate_4k_pro_c2_v1
 *
 * Verifies against freshly generated helper/expected_mp_bitrate_4k_pro_c2_v1.h:
 *   1. Structural header invariants (MP_DESIGN, MP_LIB=="libmpr.so", MP_AV_FIRST/BYTES page-aligned,
 *      all mp_av[] sites strictly inside [MP_AV_FIRST, MP_AV_FIRST + MP_AV_BYTES), guards precede writes,
 *      0 self-overlaps, mp_lm[] is read-only ELF anchor guard ONLY — zero libmpr.so writes!).
 *   2. Exact Sony Imola2 RC bitrate math `bps = (v0 + 1) << (s0 + 6)` on EVERY upgraded profile:
 *        - 9 HEVC 4K profiles: 24p/25p/30p -> 200M (L5.1 0x99), 50p/60p -> 280M (L5.2 0x9c)
 *        - 5 AVC 4K 4:2:2 10b profiles: 24p/25p/30p -> 200M (+0xf8 = 0x11805)
 *        - 3 AVC 4K 4:2:0 8b profiles: 24p/25p/30p -> 150M
 *        - 15 1080p 10-bit HEVC Proxy profiles (0x3cf61c..0x3d041c): 16M -> 33M (L5.1 Main 0x99)
 *   3. Strict zero-collision guarantee against ogfile2560_safe_c2_v3 / og_multi_file_c2_v1 profile
 *      offsets (+0x06, +0x38, +0x56, +0x8c, +0x90, +0xa7 NEVER written by bitrate_4k_pro_c2_v1!).
 */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef uint8_t  u8;
typedef uint32_t u32;
typedef uint64_t u64;

#include "expected_mp_bitrate_4k_pro_c2_v1.h"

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

static int find_av_write(u32 off, u8 len) {
    const size_t n = sizeof(mp_av) / sizeof(mp_av[0]);
    for (size_t i = 0; i < n; i++) {
        if (mp_av[i].kind == 1u && mp_av[i].off == off && mp_av[i].len == len) {
            return (int)i;
        }
    }
    return -1;
}

static void check_rc_bps(u32 rc_off, u64 min_bps, u64 max_bps, u32 want_s0, u32 want_v0) {
    int idx = find_av_write(rc_off, 16u);
    CHECK(idx >= 0, "missing 16-byte RC write");
    u32 s0 = rd_u32_le(mp_av[idx].changed + 0);
    u32 v0 = rd_u32_le(mp_av[idx].changed + 4);
    CHECK(s0 == want_s0 && v0 == want_v0, "RC (s0,v0) mismatch");
    CHECK(s0 < 20u, "RC shift out of range");
    u64 bps = ((u64)v0 + 1ULL) << (s0 + 6u);
    CHECK(bps >= min_bps && bps <= max_bps, "computed bps out of expected window");
    /* Verify accompanying 8-byte CPB write right after (+16) */
    int idx2 = find_av_write(rc_off + 16u, 8u);
    CHECK(idx2 >= 0, "missing 8-byte CPB write");
}

static void test_header_invariants(void) {
    const size_t n_av = sizeof(mp_av) / sizeof(mp_av[0]);
    const size_t n_lm = sizeof(mp_lm) / sizeof(mp_lm[0]);

    CHECK(strcmp(MP_DESIGN, "bitrate_4k_pro_c2_v1") == 0, "MP_DESIGN mismatch");
    CHECK(strcmp(MP_LIB, "libmpr.so") == 0, "MP_LIB must be libmpr.so");
    CHECK((MP_AV_FIRST & 0xfffUL) == 0UL, "MP_AV_FIRST must be 4KB aligned");
    CHECK((MP_AV_BYTES & 0xfffUL) == 0UL, "MP_AV_BYTES must be 4KB aligned");
    CHECK(n_av <= (size_t)MP_MAX && n_lm <= (size_t)MP_MAX, "site count exceeds MP_MAX");

    /* Pure av-cam.bin module: ZERO libmpr.so writes! */
    CHECK(n_lm == 1u && mp_lm[0].kind == 0u && mp_lm[0].off == 0u && mp_lm[0].len == 16u,
          "mp_lm must contain ONLY the 16B read-only ELF anchor guard");

    int seen_write = 0;
    for (size_t i = 0; i < n_av; i++) {
        u32 s = mp_av[i].off;
        u32 e = s + mp_av[i].len;
        CHECK(mp_av[i].len >= 1u && mp_av[i].len <= 16u, "len out of [1..16]");
        CHECK(s >= (u32)MP_AV_FIRST && e <= (u32)(MP_AV_FIRST + MP_AV_BYTES),
              "mp_av site outside [MP_AV_FIRST, MP_AV_FIRST + MP_AV_BYTES)");
        if (mp_av[i].kind == 0u) {
            CHECK(!seen_write, "guard must precede writes");
        } else {
            CHECK(mp_av[i].kind == 1u, "unknown kind");
            seen_write = 1;
            CHECK(memcmp(mp_av[i].stock, mp_av[i].changed, mp_av[i].len) != 0, "no-op write");
            /* Verify field offset inside 0x100 profile NEVER touches ogfile2560 fields */
            CHECK(s >= 0x3a901cu && e <= 0x3d101cu, "write outside profile table");
            u32 foff = (s - 0x3a901cu) % 0x100u;
            CHECK(foff == 0x9eu || foff == 0xacu || foff == 0xb0u ||
                  foff == 0xbcu || foff == 0xc0u || foff == 0xf8u,
                  "write hits unexpected/ogfile2560-owned profile field!");
        }
        for (size_t j = i + 1u; j < n_av; j++) {
            CHECK(!ranges_overlap(s, e, mp_av[j].off, mp_av[j].off + mp_av[j].len),
                  "self overlap in mp_av");
        }
    }
}

static void test_all_32_profiles(void) {
    /* 1. HEVC 4K 24p/25p/30p -> 200M (L5.1 0x99) */
    const u32 hevc_200m[] = { 0x3c331cu, 0x3c341cu, 0x3c351cu, 0x3c481cu, 0x3c491cu };
    for (size_t i = 0; i < sizeof(hevc_200m) / sizeof(hevc_200m[0]); i++) {
        int li = find_av_write(hevc_200m[i] + 0x9eu, 1u);
        CHECK(li >= 0 && mp_av[li].stock[0] == 0x96u && mp_av[li].changed[0] == 0x99u,
              "HEVC 200M level_idc 0x96 -> 0x99 mismatch");
        check_rc_bps(hevc_200m[i] + 0xacu, 199000000ULL, 201000000ULL, 8u, 12206u);
    }

    /* 2. HEVC 4K 50p/60p -> 280M (L5.2 0x9c) */
    const u32 hevc_280m[] = { 0x3c581cu, 0x3c591cu, 0x3c5f1cu, 0x3c601cu };
    for (size_t i = 0; i < sizeof(hevc_280m) / sizeof(hevc_280m[0]); i++) {
        int li = find_av_write(hevc_280m[i] + 0x9eu, 1u);
        CHECK(li >= 0 && mp_av[li].stock[0] == 0x99u && mp_av[li].changed[0] == 0x9cu,
              "HEVC 280M level_idc 0x99 -> 0x9c mismatch");
        check_rc_bps(hevc_280m[i] + 0xacu, 279000000ULL, 281000000ULL, 9u, 8543u);
    }

    /* 3. AVC 4K 24p/25p/30p 4:2:2 10b -> 200M (+0xf8 = 0x11805) */
    const u32 avc_200m[] = { 0x3ab51cu, 0x3ac31cu, 0x3ac41cu, 0x3b271cu, 0x3b281cu };
    for (size_t i = 0; i < sizeof(avc_200m) / sizeof(avc_200m[0]); i++) {
        check_rc_bps(avc_200m[i] + 0xb0u, 199000000ULL, 201000000ULL, 8u, 12206u);
        int fi = find_av_write(avc_200m[i] + 0xf8u, 4u);
        CHECK(fi >= 0 && rd_u32_le(mp_av[fi].stock) == 0x1805u && rd_u32_le(mp_av[fi].changed) == 0x11805u,
              "AVC 200M +0xf8 flag mismatch");
    }

    /* 4. AVC 4K 24p/25p/30p 4:2:0 8b -> 150M */
    const u32 avc_150m[] = { 0x3a9f1cu, 0x3aa01cu, 0x3aa11cu };
    for (size_t i = 0; i < sizeof(avc_150m) / sizeof(avc_150m[0]); i++) {
        check_rc_bps(avc_150m[i] + 0xb0u, 149500000ULL, 150500000ULL, 1u, 1171874u);
    }

    /* 5. All 15 1080p 10-bit HEVC Proxy profiles (0x3cf61c..0x3d041c) -> 33M (L5.1 Main 0x99) */
    for (u32 poff = 0x3cf61cu; poff <= 0x3d041cu; poff += 0x100u) {
        int li = find_av_write(poff + 0x9eu, 1u);
        CHECK(li >= 0 && mp_av[li].stock[0] == 0x7bu && mp_av[li].changed[0] == 0x99u,
              "Proxy 10b level_idc 0x7b -> 0x99 mismatch");
        check_rc_bps(poff + 0xacu, 32900000ULL, 33100000ULL, 0u, 515624u);
    }
}

int main(void) {
    test_header_invariants();
    test_all_32_profiles();
    printf("PASS test_bitrate_4k_pro_v1 (%d checks, 0 failures)\n", g_checks);
    return 0;
}
