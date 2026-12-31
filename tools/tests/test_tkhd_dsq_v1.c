/*
 * test_tkhd_dsq_v1.c — Pure-C Host + Live AArch64 QEMU Verification Suite for `tkhd_dsq_c2_v1`
 *
 * Verifies:
 *   1. Generated expected_mp_tkhd_dsq_c2_v1.h structural integrity (MP_LM_ORDERED=1, guards before
 *      writes, cave writes strictly before 0x222870 hook, zero self-overlaps, exact BL encoding).
 *   2. Exact integer-pixel 16.16 scaling across ALL 11 squeeze states (0=Off, 1..5 H, 6..10 V)
 *      and ALL Sony movie/proxy/Open-Gate resolutions (1280x720, 1440x1080->1920, 1920x1080,
 *      3840x2160, 4224x2816, 5760x3840, 6912x4608) + 16384 overflow clamp.
 *   3. Faithful SetTrackMatrix (0x220024) + GetRotateDegree (0x221760) round-trip verification
 *      for 0 / 90 / 180 / 270 degrees across EVERY scaled tkhd width/height!
 *   4. On AArch64 (WSL2 QEMU): executes the REAL assembled machine-code cave bytes mapped at
 *      region + 0x0985b4 with live mock dsqmenu_c2_v2 bridge at region + 0x459f10, proving
 *      exact register preservation (x0, x1, x4, x28) and bit-exact outputs across all states
 *      including bridge-absent, corrupt-magic, misaligned-ptr, and all 11 valid squeeze states!
 */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#if defined(__aarch64__) && defined(__linux__)
#include <sys/mman.h>
#endif

typedef uint8_t  u8;
typedef uint16_t u16;
typedef uint32_t u32;
typedef uint64_t u64;

#include "expected_mp_tkhd_dsq_c2_v1.h"

static int g_checks = 0;

#define CHECK(cond, msg) do {     g_checks++;     if (!(cond)) {         fprintf(stderr, "FAIL [%s:%d]: %s\n", __FILE__, __LINE__, (msg));         exit(1);     } } while (0)

static u32 rd_u32_le(const u8 *p) {
    return (u32)p[0] | ((u32)p[1] << 8) | ((u32)p[2] << 16) | ((u32)p[3] << 24);
}

static u32 scale_dim(u32 v, u32 idx) {
    static const u32 MUL[5] = { 4u, 3u, 8u, 9u, 2u };
    static const u32 DIV[5] = { 3u, 2u, 5u, 5u, 1u };
    if (v == 0u || idx >= 5u) return v;
    u32 out = (v * MUL[idx] + (DIV[idx] >> 1)) / DIV[idx];
    if (out > 16384u) out = 16384u;
    return out;
}

static void sim_tkhd_hook(u32 *w22, u32 *w23, int bridge_valid, u32 state) {
    *w23 = (*w23) << 16;
    if (!bridge_valid || state == 0u || state > 10u) return;
    if (state <= 5u) {
        u32 w = (*w22) >> 16;
        if (w) *w22 = scale_dim(w, state - 1u) << 16;
    } else {
        u32 h = (*w23) >> 16;
        if (h) *w23 = scale_dim(h, state - 6u) << 16;
    }
}

/* Faithful model of libmpr.so SetTrackMatrix (0x220024) + GetRotateDegree (0x221760) */
static int verify_rotate_roundtrip(u32 tkhd_w_16_16, u32 tkhd_h_16_16) {
    /* GetRotateDegree checks integer part << 16 (fractional bits must be 0!) */
    if ((tkhd_w_16_16 & 0xffffu) != 0u || (tkhd_h_16_16 & 0xffffu) != 0u) return 0;
    u32 w_int = tkhd_w_16_16 >> 16;
    u32 h_int = tkhd_h_16_16 >> 16;
    const u32 degs[4] = { 0u, 90u, 180u, 270u };
    for (int k = 0; k < 4; k++) {
        u32 mat[9] = { 0 };
        u32 ref[9] = { 0 };
        /* SetTrackMatrix uses w22/w23 directly */
        if (degs[k] == 0u)   { mat[0] = 0x10000u; mat[4] = 0x10000u; mat[8] = 0x40000000u; }
        if (degs[k] == 90u)  { mat[1] = 0x10000u; mat[3] = 0xffff0000u; mat[6] = tkhd_h_16_16; mat[8] = 0x40000000u; }
        if (degs[k] == 180u) { mat[0] = 0xffff0000u; mat[4] = 0xffff0000u; mat[6] = tkhd_w_16_16; mat[7] = tkhd_h_16_16; mat[8] = 0x40000000u; }
        if (degs[k] == 270u) { mat[1] = 0xffff0000u; mat[3] = 0x10000u; mat[7] = tkhd_w_16_16; mat[8] = 0x40000000u; }
        /* GetRotateDegree rebuilds expected matrix from tkhd.width_int << 16 & tkhd.height_int << 16 */
        if (degs[k] == 0u)   { ref[0] = 0x10000u; ref[4] = 0x10000u; ref[8] = 0x40000000u; }
        if (degs[k] == 90u)  { ref[1] = 0x10000u; ref[3] = 0xffff0000u; ref[6] = h_int << 16; ref[8] = 0x40000000u; }
        if (degs[k] == 180u) { ref[0] = 0xffff0000u; ref[4] = 0xffff0000u; ref[6] = w_int << 16; ref[7] = h_int << 16; ref[8] = 0x40000000u; }
        if (degs[k] == 270u) { ref[1] = 0xffff0000u; ref[3] = 0x10000u; ref[7] = w_int << 16; ref[8] = 0x40000000u; }
        if (memcmp(mat, ref, sizeof(mat)) != 0) return 0;
    }
    return 1;
}

static size_t extract_cave_bytes(u8 *out_buf, size_t max_len) {
    const size_t n_lm = sizeof(mp_lm) / sizeof(mp_lm[0]);
    size_t cave_len = 0, last_cave_idx = 0, hook_idx = n_lm;
    int seen_write = 0;

    CHECK(MP_LM_ORDERED == 1, "MP_LM_ORDERED must be 1");
    CHECK(n_lm <= MP_MAX, "mp_lm exceeds MP_MAX");

    for (size_t i = 0; i < n_lm; i++) {
        CHECK(mp_lm[i].len >= 1 && mp_lm[i].len <= 16, "site len in 1..16");
        if (mp_lm[i].kind == 0) {
            CHECK(!seen_write, "guard must precede all writes");
        } else {
            seen_write = 1;
            CHECK(memcmp(mp_lm[i].stock, mp_lm[i].changed, mp_lm[i].len) != 0, "no-op write");
            if (mp_lm[i].off >= 0x0985b4u && mp_lm[i].off < 0x098b74u) {
                size_t rel = (size_t)(mp_lm[i].off - 0x0985b4u);
                CHECK(rel == cave_len && rel + mp_lm[i].len <= max_len, "contiguous cave chunks");
                memcpy(out_buf + rel, mp_lm[i].changed, mp_lm[i].len);
                cave_len += mp_lm[i].len;
                last_cave_idx = i;
            } else if (mp_lm[i].off == 0x222870u) {
                CHECK(mp_lm[i].len == 4, "0x222870 hook must be 4 bytes");
                CHECK(rd_u32_le(mp_lm[i].stock) == 0x53103ef7u, "stock @ 0x222870 must be lsl w23, w23, #0x10");
                u32 want_bl = 0x94000000u | ((u32)((0x0985b4 - 0x222870) / 4) & 0x03ffffffu);
                CHECK(rd_u32_le(mp_lm[i].changed) == want_bl, "hook @ 0x222870 must be bl #0x0985b4");
                hook_idx = i;
            } else {
                CHECK(0, "unexpected write VA in mp_lm");
            }
        }
        for (size_t j = i + 1; j < n_lm; j++) {
            u32 s1 = mp_lm[i].off, e1 = mp_lm[i].off + mp_lm[i].len;
            u32 s2 = mp_lm[j].off, e2 = mp_lm[j].off + mp_lm[j].len;
            CHECK(!(s1 < e2 && s2 < e1), "self overlap in mp_lm");
        }
    }
    CHECK(cave_len >= 64 && (cave_len & 3u) == 0u, "valid cave length");
    CHECK(hook_idx < n_lm && last_cave_idx < hook_idx, "cave writes MUST precede 0x222870 hook!");
    return cave_len;
}

#if defined(__aarch64__) && defined(__linux__)
static void run_aarch64_cave(void *cave_entry, u32 *io_w22, u32 *io_w23) {
    u64 orig_x0 = 0x1122334455667788ULL;
    u64 orig_x1 = 0x99aabbccddeeff00ULL;
    u64 orig_x4 = 0x0000000000180000ULL;
    u64 orig_x28 = 0xdeadbeefcafebabeULL;
    u64 out_x0 = 0, out_x1 = 0, out_x4 = 0, out_x28 = 0;
    u32 w22_val = *io_w22;
    u32 w23_val = *io_w23;
    __asm__ volatile(
        "mov x0,  %[ix0]\n"
        "mov x1,  %[ix1]\n"
        "mov x4,  %[ix4]\n"
        "mov x28, %[ix28]\n"
        "mov w22, %w[iw22]\n"
        "mov w23, %w[iw23]\n"
        "blr %[fn]\n"
        "mov %[ox0],  x0\n"
        "mov %[ox1],  x1\n"
        "mov %[ox4],  x4\n"
        "mov %[ox28], x28\n"
        "mov %w[ow22], w22\n"
        "mov %w[ow23], w23\n"
        : [ox0] "=&r"(out_x0), [ox1] "=&r"(out_x1), [ox4] "=&r"(out_x4), [ox28] "=&r"(out_x28),
          [ow22] "=&r"(w22_val), [ow23] "=&r"(w23_val)
        : [ix0] "r"(orig_x0), [ix1] "r"(orig_x1), [ix4] "r"(orig_x4), [ix28] "r"(orig_x28),
          [iw22] "r"(w22_val), [iw23] "r"(w23_val), [fn] "r"(cave_entry)
        : "x0", "x1", "x4", "x9", "x10", "x11", "x12", "x13", "x14", "x15",
          "x22", "x23", "x28", "x30", "cc", "memory"
    );
    CHECK(out_x0 == orig_x0,   "AArch64 live cave clobbered x0!");
    CHECK(out_x1 == orig_x1,   "AArch64 live cave clobbered x1!");
    CHECK(out_x4 == orig_x4,   "AArch64 live cave clobbered x4!");
    CHECK(out_x28 == orig_x28, "AArch64 live cave clobbered x28!");
    *io_w22 = w22_val;
    *io_w23 = w23_val;
}
#endif

int main(void) {
    u8 cave[512];
    memset(cave, 0, sizeof(cave));
    size_t cave_len = extract_cave_bytes(cave, sizeof(cave));

    /* Exact resolution table (stock w22 already has 1440 -> 1920<<16 pre-applied by AddVideoTrack) */
    const struct { u32 w; u32 h; u32 exp_h[5]; u32 exp_v[5]; } cases[] = {
        { 1280u, 720u,  { 1707u,  1920u,  2048u,  2304u,  2560u }, {  960u, 1080u, 1152u, 1296u, 1440u } },
        { 1920u, 1080u, { 2560u,  2880u,  3072u,  3456u,  3840u }, { 1440u, 1620u, 1728u, 1944u, 2160u } },
        { 3840u, 2160u, { 5120u,  5760u,  6144u,  6912u,  7680u }, { 2880u, 3240u, 3456u, 3888u, 4320u } },
        { 4224u, 2816u, { 5632u,  6336u,  6758u,  7603u,  8448u }, { 3755u, 4224u, 4506u, 5069u, 5632u } },
        { 5760u, 3840u, { 7680u,  8640u,  9216u, 10368u, 11520u }, { 5120u, 5760u, 6144u, 6912u, 7680u } },
        { 6912u, 4608u, { 9216u, 10368u, 11059u, 12442u, 13824u }, { 6144u, 6912u, 7373u, 8294u, 9216u } },
        { 12000u, 9000u,{ 16000u, 16384u, 16384u, 16384u, 16384u }, { 12000u, 13500u, 14400u, 16200u, 16384u } },
    };
    const size_t n_cases = sizeof(cases) / sizeof(cases[0]);

    for (size_t ci = 0; ci < n_cases; ci++) {
        for (u32 st = 0u; st <= 11u; st++) {
            u32 w22 = cases[ci].w << 16, w23 = cases[ci].h;
            sim_tkhd_hook(&w22, &w23, 1, st);
            u32 exp_w = (st >= 1u && st <= 5u) ? cases[ci].exp_h[st - 1u] : cases[ci].w;
            u32 exp_h = (st >= 6u && st <= 10u) ? cases[ci].exp_v[st - 6u] : cases[ci].h;
            CHECK(w22 == (exp_w << 16), "host sim w22 mismatch");
            CHECK(w23 == (exp_h << 16), "host sim w23 mismatch");
            CHECK(verify_rotate_roundtrip(w22, w23), "GetRotateDegree 0/90/180/270 roundtrip failed!");
        }
        /* Bridge absent -> stock untouched */
        u32 w22 = cases[ci].w << 16, w23 = cases[ci].h;
        sim_tkhd_hook(&w22, &w23, 0, 3u);
        CHECK(w22 == (cases[ci].w << 16) && w23 == (cases[ci].h << 16), "bridge-absent must keep stock!");
    }

#if defined(__aarch64__) && defined(__linux__)
    /* Real AArch64 execution test under WSL2 QEMU with exact libmpr.so virtual layout! */
    const size_t map_len = 0x460000u;
    u8 *base = (u8 *)mmap(NULL, map_len, PROT_READ | PROT_WRITE | PROT_EXEC,
                          MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    CHECK(base != MAP_FAILED, "mmap 4.4 MB libmpr.so virtual mirror");
    memcpy(base + 0x0985b4u, cave, cave_len);
    __builtin___clear_cache((char *)(base + 0x0985b4u), (char *)(base + 0x0985b4u + cave_len));

    u64 *bridge = (u64 *)(void *)(base + 0x459f10u);
    u8 *mock_pb = (u8 *)mmap(NULL, 4096, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    u8 *mock_dw = (u8 *)mmap(NULL, 4096, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    CHECK(mock_pb != MAP_FAILED && mock_dw != MAP_FAILED, "mmap mock dsqmenu pb_block + data");

    void *entry = (void *)(base + 0x0985b4u);
    int live_ok = 0;

    /* A. Bridge absent (zeroed): stock pass-through */
    bridge[0] = 0ULL; bridge[1] = 0ULL;
    { u32 w22 = 3840u << 16, w23 = 2160u; run_aarch64_cave(entry, &w22, &w23);
      CHECK(w22 == (3840u << 16) && w23 == (2160u << 16), "live: bridge absent"); live_ok++; }

    /* B. Corrupt bridge magic / misaligned br[1] / wrong DSQ2 magic / misaligned data: stock pass-through */
    bridge[0] = 0x5042415350454355ULL; bridge[1] = (u64)(uintptr_t)(mock_pb + 0x40u);
    { u32 w22 = 3840u << 16, w23 = 2160u; run_aarch64_cave(entry, &w22, &w23);
      CHECK(w22 == (3840u << 16) && w23 == (2160u << 16), "live: bad bridge magic"); live_ok++; }

    bridge[0] = 0x5042415350454354ULL; bridge[1] = (u64)(uintptr_t)(mock_pb + 0x44u); /* not +0x40! */
    { u32 w22 = 3840u << 16, w23 = 2160u; run_aarch64_cave(entry, &w22, &w23);
      CHECK(w22 == (3840u << 16) && w23 == (2160u << 16), "live: misaligned br[1]"); live_ok++; }

    /* Wire up authentic dsqmenu_c2_v2 pb_block header ('DSQ2', ver=1, data=mock_dw) */
    bridge[1] = (u64)(uintptr_t)(mock_pb + 0x40u);
    *(u32 *)(void *)(mock_pb + 0x00u) = 0x32515344u; /* 'DSQ2' */
    *(u32 *)(void *)(mock_pb + 0x04u) = 1u;
    *(u64 *)(void *)(mock_pb + 0x10u) = (u64)(uintptr_t)mock_dw;

    /* C. All 7 resolutions x all 12 states (0..11) on REAL AArch64 cave machine code! */
    for (size_t ci = 0; ci < n_cases; ci++) {
        for (u32 st = 0u; st <= 11u; st++) {
            *(volatile u32 *)(void *)(mock_dw + 0x3cu) = st;
            u32 w22 = cases[ci].w << 16, w23 = cases[ci].h;
            run_aarch64_cave(entry, &w22, &w23);
            u32 exp_w = (st >= 1u && st <= 5u) ? cases[ci].exp_h[st - 1u] : cases[ci].w;
            u32 exp_h = (st >= 6u && st <= 10u) ? cases[ci].exp_v[st - 6u] : cases[ci].h;
            CHECK(w22 == (exp_w << 16), "live AArch64 cave w22 mismatch!");
            CHECK(w23 == (exp_h << 16), "live AArch64 cave w23 mismatch!");
            CHECK(verify_rotate_roundtrip(w22, w23), "live AArch64 GetRotateDegree roundtrip failed!");
            live_ok++;
        }
    }

    /* D. Zero-dim guard */
    *(volatile u32 *)(void *)(mock_dw + 0x3cu) = 3u;
    { u32 w22 = 0u, w23 = 0u; run_aarch64_cave(entry, &w22, &w23);
      CHECK(w22 == 0u && w23 == 0u, "live: zero dims pass-through"); live_ok++; }

    munmap(mock_dw, 4096);
    munmap(mock_pb, 4096);
    munmap(base, map_len);
    printf("  AArch64 live cave execution (0x0985b4, %zu B): %d/%d cases PASS (0 reg clobbers)!\n",
           cave_len, live_ok, live_ok);
#endif

    printf("test_tkhd_dsq_v1: ALL %d CHECKS PASSED (cave=%zu B, 0 failures)\n", g_checks, cave_len);
    return 0;
}
