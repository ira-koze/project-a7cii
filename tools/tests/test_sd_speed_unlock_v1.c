/*
 * test_sd_speed_unlock_v1.c — Real AArch64 Machine-Code Execution Unit Tests for
 *                             `sd_speed_unlock_c2_v1` (executed under WSL2 qemu-aarch64!)
 *
 * Maps an executable RWX page, copies the EXACT patched AArch64 machine code emitted into
 * `expected_mp_sd_speed_unlock_c2_v1.h` (Gate 1: libmpr.so 0x1056b0 + 0x1058a0/0x1058d4)
 * and `expected_mp_sd_speed_unlock_app_c2_v1.h` (Gate 2: appFw.so 0x01655fa0 cave),
 * executes them natively on Cortex-A53 AArch64, and verifies every card class:
 *   - Class 4 (32 Mbps)      -> BLOCKED safely
 *   - V10 / C10 (80 Mbps)    -> C10 only, U3/V60/V90/CFx BLOCKED safely!
 *   - Sub-V30 (160 Mbps)     -> V60/V90/CFx BLOCKED safely!
 *   - V30 FAT32 SDHC (240)   -> FAT32 V60/V90 BLOCKED safely, appFw unclamped!
 *   - V30 SDXC (240 Mbps)    -> UNLOCKED across V60/V90/CFx + all 6 appFw HAITA gates!
 *   - V60 SDXC (480 Mbps)    -> UNLOCKED!
 *   - V90 SDXC (720 Mbps)    -> UNLOCKED!
 *   - CFexpress (1600/3600)  -> UNLOCKED (and 3600 Mbps preserved without downgrade!)
 */
#include <stdio.h>
#include <stdint.h>
#include <string.h>
#include <sys/mman.h>

typedef uint8_t  u8;
typedef uint32_t u32;
typedef uint64_t u64;

struct mp_site { u32 off; u8 len, kind; u8 stock[16], changed[16]; };

#define mp_lm mpr_lm
#define mp_ld mpr_ld
#include "expected_mp_sd_speed_unlock_c2_v1.h"
#undef mp_lm
#undef mp_ld
#undef MP_DESIGN
#undef MP_LIB
#undef MP_N_LM
#undef MP_N_LD
#undef MP_MAX

#define mp_lm app_lm
#define mp_ld app_ld
#include "expected_mp_sd_speed_unlock_app_c2_v1.h"
#undef mp_lm
#undef mp_ld

typedef uint32_t (*mpr_cmp_fn_t)(uint32_t req_mbps, uint32_t card_mbps, uint32_t strict);
typedef uint32_t (*app_cave_harness_t)(uint32_t *drive_info, uint32_t raw_mbps);

static int g_checks = 0;
#define CHECK(cond, msg) do { \
    g_checks++; \
    if (!(cond)) { \
        fprintf(stderr, "FAIL [%d]: %s (line %d)\n", g_checks, msg, __LINE__); \
        return 1; \
    } \
} while (0)

/* Exact model of libmpr.so RateCheck::GetMediaTransferRateInh (0x1056d0..0x105920)
 * invoking our REAL compiled AArch64 comparator + exact patched cset w1, hs check! */
static uint32_t sim_libmpr_ratecheck(mpr_cmp_fn_t cmp_fn, uint32_t req_tier,
                                     uint32_t card_mbps, uint16_t raw_media_type, int patched_media_check) {
    /* req_tier: 0=C10(80), 1=U3(120), 2=V60(400), 3=V90(600), 4=VPG200(1350), 5=VPG400(2700) */
    uint32_t inh = 0u;
    if (req_tier == 0u) {
        if ((cmp_fn(80u, card_mbps, 0u) & 0xffu) == 0u) inh = 0x800u;
    } else if (req_tier == 1u) {
        if ((cmp_fn(120u, card_mbps, 1u) & 0xffu) == 0u) inh = 0x1000u;
    } else if (req_tier == 2u) {
        uint32_t ok_spd = cmp_fn(400u, card_mbps, 1u);
        uint32_t ok_typ = patched_media_check ? (raw_media_type >= 4u) : (raw_media_type == 4u);
        if ((ok_spd & ok_typ) == 0u) inh = 0x2000u;
    } else if (req_tier == 3u) {
        uint32_t ok_spd = cmp_fn(600u, card_mbps, 1u);
        uint32_t ok_typ = patched_media_check ? (raw_media_type >= 4u) : (raw_media_type == 4u);
        if ((ok_spd & ok_typ) == 0u) inh = 0x4000u;
    } else if (req_tier == 4u) {
        if ((cmp_fn(1350u, card_mbps, 1u) & 0xffu) == 0u) inh = 0x8000u;
    } else if (req_tier == 5u) {
        if ((cmp_fn(2700u, card_mbps, 1u) & 0xffu) == 0u) inh = 0x10000u;
    }
    return inh;
}

/* Exact model of appFw.so 0x2694150 HAITA media_transfer_rate_under_* thresholds */
static uint32_t sim_appfw_haita_flags(uint32_t reported_mbps) {
    static const uint32_t thr[6] = { 100u, 200u, 400u, 600u, 1350u, 2700u };
    uint32_t mask = 0u;
    for (uint32_t i = 0; i < 6u; i++) {
        /* Stock 0x2694150 checks: cmp w22, w0; b.hi <clear_flag> (so <= threshold sets inhibit!) */
        if (reported_mbps <= thr[i]) mask |= (1u << i);
    }
    return mask;
}

int main(void) {
    uint8_t *rwx = (uint8_t *)mmap(NULL, 4096, PROT_READ | PROT_WRITE | PROT_EXEC,
                                   MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    CHECK(rwx != MAP_FAILED, "mmap RWX page for AArch64 execution");

    /* 1. Extract Gate 1 (32 B patched comparator + 32 B stock comparator) directly from mpr_lm[] */
    uint8_t mpr_patch[32], mpr_stock[32];
    int got_0 = 0, got_1 = 0, got_hs_a = 0, got_hs_b = 0;
    for (uint32_t i = 0; i < (uint32_t)(sizeof(mpr_lm) / sizeof(mpr_lm[0])); i++) {
        if (mpr_lm[i].off == 0x1056b0u && mpr_lm[i].len == 16u) {
            memcpy(mpr_patch + 0, mpr_lm[i].changed, 16);
            memcpy(mpr_stock + 0, mpr_lm[i].stock,   16);
            got_0 = 1;
        } else if (mpr_lm[i].off == 0x1056c0u && mpr_lm[i].len == 16u) {
            memcpy(mpr_patch + 16, mpr_lm[i].changed, 16);
            memcpy(mpr_stock + 16, mpr_lm[i].stock,   16);
            got_1 = 1;
        } else if (mpr_lm[i].off == 0x1058a0u && mpr_lm[i].len == 4u) {
            /* cset w1, hs == 0x1a9f37e1 */
            uint32_t w; memcpy(&w, mpr_lm[i].changed, 4);
            CHECK(w == 0x1a9f37e1u, "0x1058a0 patched to cset w1, hs");
            got_hs_a = 1;
        } else if (mpr_lm[i].off == 0x1058d4u && mpr_lm[i].len == 4u) {
            uint32_t w; memcpy(&w, mpr_lm[i].changed, 4);
            CHECK(w == 0x1a9f37e1u, "0x1058d4 patched to cset w1, hs");
            got_hs_b = 1;
        }
    }
    CHECK(got_0 && got_1 && got_hs_a && got_hs_b, "all libmpr.so Gate 1 sites found in header");

    memcpy(rwx + 0x000, mpr_stock, 32);
    memcpy(rwx + 0x040, mpr_patch, 32);

    /* 2. Extract Gate 2 (40 B cave @ 0x01655fa0) from app_lm[], replace final `b 0x3551b28`
     *    with `ret` ONLY inside our test wrapper while verifying the exact branch offset separately! */
    uint8_t app_cave[40];
    int got_c0 = 0, got_c1 = 0, got_c2 = 0, got_hook = 0;
    for (uint32_t i = 0; i < (uint32_t)(sizeof(app_lm) / sizeof(app_lm[0])); i++) {
        if (app_lm[i].off == 0x01655fa0u && app_lm[i].len == 16u) { memcpy(app_cave + 0,  app_lm[i].changed, 16); got_c0 = 1; }
        if (app_lm[i].off == 0x01655fb0u && app_lm[i].len == 16u) { memcpy(app_cave + 16, app_lm[i].changed, 16); got_c1 = 1; }
        if (app_lm[i].off == 0x01655fc0u && app_lm[i].len == 8u)  { memcpy(app_cave + 32, app_lm[i].changed, 8);  got_c2 = 1; }
        if (app_lm[i].off == 0x03551b24u && app_lm[i].len == 4u)  { got_hook = 1; }
    }
    CHECK(got_c0 && got_c1 && got_c2 && got_hook, "all appFw.so Gate 2 cave + hook sites found");

    /* Verify exact final branch target of app_cave[36..39]: b 0x3551b28 from 0x01655fc4 */
    uint32_t b_ret_word = 0;
    memcpy(&b_ret_word, app_cave + 36, 4);
    CHECK((b_ret_word >> 26) == 0x05u, "cave tail is unconditional B");
    int32_t imm26 = (int32_t)(b_ret_word & 0x03ffffffu);
    if (imm26 & 0x02000000) imm26 -= 0x04000000;
    CHECK((uint64_t)(0x01655fc4LL + (int64_t)imm26 * 4LL) == 0x03551b28ULL, "cave tail branches to exact 0x3551b28");

    /* Build AArch64 wrapper at rwx + 0x100:
     *   stp x19, x30, [sp, #-16]!
     *   mov x19, x0          (x19 = drive_info struct pointer)
     *   mov w0, w1           (w0  = raw transfer_rate_mbps)
     *   <first 9 insns (36 B) of real app_cave verbatim!>
     *   ldp x19, x30, [sp], #16
     *   ret
     */
    uint32_t *wp = (uint32_t *)(rwx + 0x100);
    wp[0] = 0xa9bf7bf3u; /* stp x19, x30, [sp, #-16]! */
    wp[1] = 0xaa0003f3u; /* mov x19, x0 */
    wp[2] = 0x2a0103e0u; /* mov w0, w1 */
    memcpy(&wp[3], app_cave, 36); /* 9 REAL cave instructions verbatim! */
    wp[12] = 0xa8c17bf3u; /* ldp x19, x30, [sp], #16 */
    wp[13] = 0xd65f03c0u; /* ret */

    __builtin___clear_cache((char *)rwx, (char *)(rwx + 4096));

    mpr_cmp_fn_t stock_cmp = (mpr_cmp_fn_t)(rwx + 0x000);
    mpr_cmp_fn_t patch_cmp = (mpr_cmp_fn_t)(rwx + 0x040);
    app_cave_harness_t run_cave = (app_cave_harness_t)(rwx + 0x100);

    /* Confirm STOCK behavior first: V30 (240 Mbps) is BLOCKED by Sony on V60/V90/CFx! */
    CHECK(sim_libmpr_ratecheck(stock_cmp, 2u, 240u, 4u, 0) == 0x2000u, "stock blocks V30 on V60");
    CHECK(sim_libmpr_ratecheck(stock_cmp, 3u, 240u, 4u, 0) == 0x4000u, "stock blocks V30 on V90");
    CHECK(sim_libmpr_ratecheck(stock_cmp, 4u, 240u, 4u, 0) == 0x8000u, "stock blocks V30 on VPG200");

    /* === TEST MATRIX ON REAL EXECUTED AARCH64 MACHINE CODE === */

    /* Case 1: Class 4 / Slow SD (32 Mbps, SDXC) -> BLOCKED SAFELY! */
    for (uint32_t t = 0; t < 6u; t++) {
        CHECK(sim_libmpr_ratecheck(patch_cmp, t, 32u, 4u, 1) != 0u, "Class 4 (32 Mbps) stays blocked on all tiers");
    }
    {
        uint32_t drv[8] = { 0, 0, 4u /* SDXC */, 0 };
        run_cave(drv, 32u);
        CHECK(drv[3] == 32u, "appFw cave preserves true 32 Mbps for Class 4");
        CHECK(sim_appfw_haita_flags(drv[3]) == 0x3Fu, "Class 4 keeps all 6 HAITA blocks");
    }

    /* Case 2: V10 / C10 SDXC (80 Mbps) -> C10 allowed, U3/V60/V90/CFx STILL BLOCKED SAFELY! */
    CHECK(sim_libmpr_ratecheck(patch_cmp, 0u, 80u, 4u, 1) == 0u,      "V10 (80 Mbps) passes C10");
    CHECK(sim_libmpr_ratecheck(patch_cmp, 1u, 80u, 4u, 1) == 0x1000u, "V10 (80 Mbps) BLOCKED on U3/V30!");
    CHECK(sim_libmpr_ratecheck(patch_cmp, 2u, 80u, 4u, 1) == 0x2000u, "V10 (80 Mbps) BLOCKED on V60!");
    CHECK(sim_libmpr_ratecheck(patch_cmp, 3u, 80u, 4u, 1) == 0x4000u, "V10 (80 Mbps) BLOCKED on V90!");
    CHECK(sim_libmpr_ratecheck(patch_cmp, 4u, 80u, 4u, 1) == 0x8000u, "V10 (80 Mbps) BLOCKED on VPG200!");
    CHECK(sim_libmpr_ratecheck(patch_cmp, 5u, 80u, 4u, 1) == 0x10000u,"V10 (80 Mbps) BLOCKED on VPG400!");
    {
        uint32_t drv[8] = { 0, 0, 4u /* SDXC */, 0 };
        run_cave(drv, 80u);
        CHECK(drv[3] == 80u, "appFw cave preserves true 80 Mbps for V10 (no bypass!)");
        CHECK(sim_appfw_haita_flags(drv[3]) == 0x3Fu, "V10 keeps all 6 HAITA inhibits");
    }

    /* Case 3: Sub-V30 boundary (239 Mbps, SDXC) -> STILL BLOCKED on V60/V90/CFx! */
    CHECK(sim_libmpr_ratecheck(patch_cmp, 2u, 239u, 4u, 1) == 0x2000u, "239 Mbps (< 240 floor) still blocked on V60");
    {
        uint32_t drv[8] = { 0, 0, 4u, 0 };
        run_cave(drv, 239u);
        CHECK(drv[3] == 239u, "239 Mbps (< 240 floor) NOT clamped by appFw cave");
    }

    /* Case 4: V30 FAT32 SDHC (240 Mbps, raw_type=3 / mapped=3) -> FAT32 safety preserved! */
    CHECK(sim_libmpr_ratecheck(patch_cmp, 2u, 240u, 3u, 1) == 0x2000u, "FAT32 SDHC (type=3) still blocked on V60");
    CHECK(sim_libmpr_ratecheck(patch_cmp, 3u, 240u, 3u, 1) == 0x4000u, "FAT32 SDHC (type=3) still blocked on V90");
    {
        uint32_t drv[8] = { 0, 0, 3u /* SDHC */, 0 };
        run_cave(drv, 240u);
        CHECK(drv[3] == 240u, "FAT32 SDHC (mapped=3) NOT clamped by appFw cave");
    }

    /* Case 5: V30 SDXC (240 Mbps, raw_type=4 / mapped=4) -> FULLY UNLOCKED! */
    for (uint32_t t = 0; t < 6u; t++) {
        CHECK(sim_libmpr_ratecheck(patch_cmp, t, 240u, 4u, 1) == 0u, "V30 SDXC (240 Mbps) UNLOCKED on all 6 tiers!");
    }
    {
        uint32_t drv[8] = { 0, 0, 4u /* SDXC */, 0 };
        run_cave(drv, 240u);
        CHECK(drv[3] == 3200u, "V30 SDXC clamped to 3200 Mbps in appFw cave");
        CHECK(sim_appfw_haita_flags(drv[3]) == 0u, "V30 SDXC clears all 6 appFw HAITA flags!");
    }

    /* Case 6: V60 SDXC (480 Mbps, raw_type=4 / mapped=4) -> FULLY UNLOCKED! */
    for (uint32_t t = 0; t < 6u; t++) {
        CHECK(sim_libmpr_ratecheck(patch_cmp, t, 480u, 4u, 1) == 0u, "V60 SDXC (480 Mbps) UNLOCKED on all 6 tiers!");
    }
    {
        uint32_t drv[8] = { 0, 0, 4u, 0 };
        run_cave(drv, 480u);
        CHECK(drv[3] == 3200u && sim_appfw_haita_flags(drv[3]) == 0u, "V60 SDXC clears all 6 HAITA flags");
    }

    /* Case 7: V90 SDXC (720 Mbps, raw_type=4 / mapped=4) -> FULLY UNLOCKED! */
    for (uint32_t t = 0; t < 6u; t++) {
        CHECK(sim_libmpr_ratecheck(patch_cmp, t, 720u, 4u, 1) == 0u, "V90 SDXC (720 Mbps) UNLOCKED on all 6 tiers!");
    }
    {
        uint32_t drv[8] = { 0, 0, 4u, 0 };
        run_cave(drv, 720u);
        CHECK(drv[3] == 3200u && sim_appfw_haita_flags(drv[3]) == 0u, "V90 SDXC clears all 6 HAITA flags");
    }

    /* Case 8: CFexpress Type A VPG200 (1600 Mbps, raw_type=16 / mapped=5) & VPG400+ (3600 Mbps) */
    for (uint32_t t = 0; t < 6u; t++) {
        CHECK(sim_libmpr_ratecheck(patch_cmp, t, 1600u, 16u, 1) == 0u, "CFexpress (1600 Mbps) UNLOCKED on all 6 tiers!");
        CHECK(sim_libmpr_ratecheck(patch_cmp, t, 3600u, 16u, 1) == 0u, "CFexpress (3600 Mbps) UNLOCKED on all 6 tiers!");
    }
    {
        uint32_t drv1[8] = { 0, 0, 5u /* CFx */, 0 };
        run_cave(drv1, 1600u);
        CHECK(drv1[3] == 3200u && sim_appfw_haita_flags(drv1[3]) == 0u, "CFx 1600 Mbps clears all 6 HAITA flags");

        uint32_t drv2[8] = { 0, 0, 5u /* CFx */, 0 };
        run_cave(drv2, 3600u);
        CHECK(drv2[3] == 3600u && sim_appfw_haita_flags(drv2[3]) == 0u, "CFx 3600 Mbps preserved without downgrade!");
    }

    munmap(rwx, 4096);
    printf("sd_speed_unlock_c2_v1 QEMU AArch64 machine-code tests: %d/%d PASS! (C4/V10/FAT32 blocked; V30/V60/V90/CFx unlocked!)\n",
           g_checks, g_checks);
    return 0;
}
