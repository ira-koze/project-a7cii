/*
 * test_big6_pro_v1.c — Host unit tests (-O2 -Wall -Wextra -Werror) for big6_pro_c2_v1
 *
 * Verifies:
 *   1. scr7286_0001 Swipe Up handler (0x238c0fc..0x238c16c) stock vs patched branch behavior:
 *      - Stock cbnz @ 0x238c130 blocks Swipe Up dismissal when MID 0x3eb Swipe Down == Off (1).
 *      - Patched nop @ 0x238c130 allows upward swipe (dy < 0, |dx/dy| < threshold) regardless of
 *        Swipe Down setting, while STILL rejecting downward swipes (dy >= 0) and horizontal swipes.
 *   2. Custom Key 14-byte column mask invariants (HOME, Preset Focus/Zoom 1..5, Audio Signal Volume):
 *      - HOME only enables Movie custom buttons (bytes 6,7,11); never Still, Dials, or Playback.
 *      - Preset Focus/Zoom 1..5 match FX2/A7RV hold-key mask (bytes 0,5,6,11); never non-hold keys or dials.
 *      - Audio Signal Volume matches Audio Signal(Shooting) mask (bytes 0,1,5,6,7,11).
 *   3. Fn Menu 64-byte slot layout, group count bounds (<= 26), leaf scr1 shooting-layer resolution,
 *      non-0xffffffff native icon IDs, and MP_LM_ORDERED write ordering (items BEFORE count bumps).
 *   4. Generated expected_mp_big6_pro_c2_v1.h structural integrity (guards, stock!=changed, len<=16,
 *      mp_ld_foff == off - 0x10000, zero self-overlaps, exact ARM64 NOP encoding at 0x238c130).
 */
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef uint8_t  u8;
typedef uint32_t u32;
typedef uint64_t u64;

#include "expected_mp_big6_pro_c2_v1.h"

static int g_checks = 0;

#define CHECK(cond, msg) do { \
    g_checks++; \
    if (!(cond)) { \
        fprintf(stderr, "FAIL [%s:%d]: %s\n", __FILE__, __LINE__, (msg)); \
        exit(1); \
    } \
} while (0)

/* Faithful model of scr7286_0001_controller::swipe_up (0x238c0fc..0x238c16c) */
static int sim_scr7286_swipe_up(int swipe_down_setting, int32_t dx, int32_t dy,
                                double slope_thresh, int patched_nop) {
    /* 0x238c130: stock is `cbnz w22, #0x238c16c`; patched is `nop` */
    if (!patched_nop && swipe_down_setting != 0) {
        return 0; /* dismissed = false */
    }
    /* 0x238c138: tbz w2, #31, #0x238c16c (require dy < 0, i.e., upward swipe) */
    if (dy >= 0) {
        return 0;
    }
    /* 0x238c140..0x238c15c: sdiv w0, dx, dy; abs(w0); scvtf d0; fcmpe d0, d1; b.pl skip */
    int32_t q = dx / dy;
    if (q < 0) q = -q;
    if ((double)q >= slope_thresh) {
        return 0;
    }
    /* 0x238c160..0x238c168: calls 0x238bcac(this, 0) -> dismiss Big6 */
    return 1;
}

/* Faithful model of open_fn_screen (0x1b63a50) */
static u32 sim_open_fn_screen(u32 scr0, u32 scr1, u64 fn_a0, u64 fn_98) {
    if (fn_a0 != 0) return 0xFFFFFFFFu;
    if (scr1 != 0x4b7u) return scr1;
    if (fn_98 != 0) return 0xFFFFFFFFu;
    return scr0;
}

static u32 rd_u32_le(const u8 *p) {
    return (u32)p[0] | ((u32)p[1] << 8) | ((u32)p[2] << 16) | ((u32)p[3] << 24);
}

static void test_swipe_up_branch(void) {
    /* Verify 0x238c130 patch entry exists in mp_lm[] and encodes exact ARM64 NOP */
    int found = 0;
    for (size_t i = 0; i < sizeof(mp_lm) / sizeof(mp_lm[0]); i++) {
        if (mp_lm[i].off == 0x238c130u && mp_lm[i].kind == 1) {
            CHECK(mp_lm[i].len == 4, "0x238c130 must be 4 bytes");
            CHECK(rd_u32_le(mp_lm[i].stock) == 0x350001f6u, "stock @ 0x238c130 must be cbnz w22, #0x238c16c");
            CHECK(rd_u32_le(mp_lm[i].changed) == 0xd503201fu, "patched @ 0x238c130 must be ARM64 nop");
            found = 1;
        }
    }
    CHECK(found == 1, "missing 0x238c130 Swipe Up patch in mp_lm");

    const double thresh = 1.0;
    /* Swipe Down = 0 (Open Home Screen): both stock and patched dismiss on clean upward swipe */
    CHECK(sim_scr7286_swipe_up(0,   0, -100, thresh, 0) == 1, "stock dismisses when Swipe Down = Open");
    CHECK(sim_scr7286_swipe_up(0,   0, -100, thresh, 1) == 1, "patched dismisses when Swipe Down = Open");
    CHECK(sim_scr7286_swipe_up(0,  50, -100, thresh, 1) == 1, "patched dismisses on slight diagonal up");

    /* Swipe Down = 1 (Off — user opens Big6 via HOME Custom Key): stock fails, patched succeeds! */
    CHECK(sim_scr7286_swipe_up(1,   0, -100, thresh, 0) == 0, "stock blocks Swipe Up when Swipe Down = Off");
    CHECK(sim_scr7286_swipe_up(1,   0, -100, thresh, 1) == 1, "patched allows Swipe Up when Swipe Down = Off");
    CHECK(sim_scr7286_swipe_up(1, -40, -100, thresh, 1) == 1, "patched allows upward diagonal swipe");

    /* Rejection cases MUST stay rejected even when patched! */
    CHECK(sim_scr7286_swipe_up(1,   0,    0, thresh, 1) == 0, "dy == 0 rejected");
    CHECK(sim_scr7286_swipe_up(1,   0,  100, thresh, 1) == 0, "downward swipe dy > 0 rejected");
    CHECK(sim_scr7286_swipe_up(1, 200, -100, thresh, 1) == 0, "horizontal swipe |dx/dy|>=1 rejected");
    CHECK(sim_scr7286_swipe_up(1,-150, -100, thresh, 1) == 0, "horizontal-left swipe rejected");
}

static void test_custom_key_masks(void) {
    const u8 want_home[14]  = {0,0,0,0,0,0, 1,1,0,0,0,1, 0,0};
    const u8 want_hold[14]  = {1,0,0,0,0,1, 1,0,0,0,0,1, 0,0};
    const u8 want_both[14]  = {1,1,0,0,0,1, 1,1,0,0,0,1, 0,0};
    const u8 zero14[14]     = {0};

    const u32 hold_vas[5] = {0x3e6eb2eu, 0x3e6ec3eu, 0x3e6ed4eu, 0x3e6ee5eu, 0x3e6ef6eu};
    int seen_home = 0, seen_vol = 0, seen_hold = 0;

    for (size_t i = 0; i < sizeof(mp_lm) / sizeof(mp_lm[0]); i++) {
        if (mp_lm[i].kind != 1) continue;
        if (mp_lm[i].off == 0x3ea2b76u) {
            CHECK(mp_lm[i].len == 14, "HOME CK write len == 14");
            CHECK(memcmp(mp_lm[i].stock, zero14, 14) == 0, "HOME CK stock must be 0");
            CHECK(memcmp(mp_lm[i].changed, want_home, 14) == 0, "HOME CK mask must be Movie-only keys (6,7,11)");
            /* Never Still (0..5), never Movie dials (8..10), never Playback (12..13) */
            for (int k = 0; k < 6; k++) CHECK(mp_lm[i].changed[k] == 0, "HOME must not enable Still keys");
            for (int k = 8; k <= 10; k++) CHECK(mp_lm[i].changed[k] == 0, "HOME must not enable Movie dials");
            CHECK(mp_lm[i].changed[12] == 0 && mp_lm[i].changed[13] == 0, "HOME must not enable Playback keys");
            seen_home++;
        } else if (mp_lm[i].off == 0x3eaf8dau) {
            CHECK(mp_lm[i].len == 14, "AudioSigVol CK len == 14");
            CHECK(memcmp(mp_lm[i].stock, zero14, 14) == 0, "AudioSigVol CK stock == 0");
            CHECK(memcmp(mp_lm[i].changed, want_both, 14) == 0, "AudioSigVol CK mask mismatch");
            seen_vol++;
        } else {
            for (int p = 0; p < 5; p++) {
                if (mp_lm[i].off == hold_vas[p]) {
                    CHECK(mp_lm[i].len == 14, "PresetFZ CK len == 14");
                    CHECK(memcmp(mp_lm[i].stock, zero14, 14) == 0, "PresetFZ CK stock == 0");
                    CHECK(memcmp(mp_lm[i].changed, want_hold, 14) == 0, "PresetFZ CK must match hold-key mask (0,5,6,11)");
                    /* Hold keys must NOT enable non-hold buttons (1,7) or dials (2..4,8..10) */
                    CHECK(mp_lm[i].changed[1] == 0 && mp_lm[i].changed[7] == 0, "PresetFZ must not enable non-hold keys");
                    seen_hold++;
                }
            }
        }
    }
    CHECK(seen_home == 1, "expected exactly 1 HOME CK entry");
    CHECK(seen_vol  == 1, "expected exactly 1 AudioSigVol CK entry");
    CHECK(seen_hold == 5, "expected exactly 5 PresetFZ CK entries");
}

static void test_fn_ordering_and_leaves(void) {
    /* Verify every appended Fn Menu group writes ALL new slot fields strictly BEFORE its count bump! */
    struct { u32 cnt_va; u32 old_cnt; u32 new_cnt; } groups[6] = {
        {0x3e1e350u, 4,  6},  /* T0/G10: Swipe Down (Open Home Screen / Off) + Shoot. Timing Display */
        {0x3e1e9dcu, 2,  3},  /* T0/G11: Aspect Marker (Movie) */
        {0x3e21130u, 2,  3},  /* T1/G4:  WB Capt. Frame Size */
        {0x3e24c28u, 6,  7},  /* T2/G0:  Preset Focus/Zoom */
        {0x3e25940u, 10, 11}, /* T2/G2:  Regist. Faces Priority */
        {0x3e30390u, 6,  7},  /* T4/G2:  Vertical Display */
    };
    const size_t n_lm = sizeof(mp_lm) / sizeof(mp_lm[0]);
    for (int g = 0; g < 6; g++) {
        CHECK(groups[g].new_cnt <= 26, "Fn group count must be <= 26");
        size_t cnt_idx = n_lm;
        for (size_t i = 0; i < n_lm; i++) {
            if (mp_lm[i].kind == 1 && mp_lm[i].off == groups[g].cnt_va) {
                CHECK(mp_lm[i].len == 4, "Fn count write must be 4 bytes");
                CHECK(rd_u32_le(mp_lm[i].stock) == groups[g].old_cnt, "Fn old count mismatch");
                CHECK(rd_u32_le(mp_lm[i].changed) == groups[g].new_cnt, "Fn new count mismatch");
                cnt_idx = i;
                break;
            }
        }
        CHECK(cnt_idx < n_lm, "missing Fn group count bump");

        /* Check every new slot [old_cnt..new_cnt-1] has its didx AND vis writes strictly BEFORE cnt_idx */
        for (u32 slot = groups[g].old_cnt; slot < groups[g].new_cnt; slot++) {
            u32 slot_base = groups[g].cnt_va + 4u + slot * 0x40u;
            int found_didx = 0, found_vis = 0;
            for (size_t i = 0; i < cnt_idx; i++) {
                if (mp_lm[i].kind != 1) continue;
                if (mp_lm[i].off == slot_base && mp_lm[i].len == 4) found_didx = 1;
                if (mp_lm[i].off >= slot_base + 0x1fu && mp_lm[i].off < slot_base + 0x22u) found_vis = 1;
            }
            CHECK(found_didx == 1, "Fn slot didx write must precede count bump");
            CHECK(found_vis  == 1, "Fn slot col9 vis write must precede count bump");
        }
    }

    /* Verify open_fn_screen resolution for all 7 appended + 1 AudioSigVol leaves */
    struct { u32 scr0; u32 patched_scr1; u32 expected; } screens[8] = {
        {0x0f5u, 0x4b7u, 0x0f5u}, /* Audio Signal Volume -> native scr7269_0001 */
        {0x158u, 0x4b7u, 0x158u}, /* Preset Focus/Zoom -> native scr7271_0001 */
        {0x2e1u, 0x0d4u, 0x0d4u}, /* Aspect Marker -> shooting-layer picker 0xd4 */
        {0x2e1u, 0x0d4u, 0x0d4u}, /* Swipe Down -> 0xd4 */
        {0x2e1u, 0x0d4u, 0x0d4u}, /* Shoot. Timing Display -> 0xd4 */
        {0x2e1u, 0x0d4u, 0x0d4u}, /* WB Capt. Frame Size -> 0xd4 */
        {0x2e1u, 0x0d4u, 0x0d4u}, /* Regist. Faces Priority -> 0xd4 */
        {0x2e1u, 0x0d4u, 0x0d4u}, /* Vertical Display -> 0xd4 */
    };
    for (int k = 0; k < 8; k++) {
        u32 got = sim_open_fn_screen(screens[k].scr0, screens[k].patched_scr1, 0, 0);
        CHECK(got == screens[k].expected, "Fn screen resolution mismatch");
        CHECK(got != 0x2e1u && got != 0x4b7u, "Fn screen must never resolve to menu-layer 0x2e1 or sentinel 0x4b7");
    }

    /* Verify every MP_LD write is 4 bytes and writes either scr1=0xd4 or a valid 0x0200xxxx icon */
    const size_t n_ld = sizeof(mp_ld) / sizeof(mp_ld[0]);
    CHECK(n_ld == sizeof(mp_ld_foff) / sizeof(mp_ld_foff[0]), "mp_ld_foff length mismatch");
    int scr1_writes = 0, icon_writes = 0;
    for (size_t i = 0; i < n_ld; i++) {
        CHECK(mp_ld_foff[i] == mp_ld[i].off - 0x10000u, "mp_ld_foff must equal VA - 0x10000");
        if (mp_ld[i].kind == 0) continue;
        CHECK(mp_ld[i].len == 4, "all big6_pro MP_LD writes must be 4-byte u32");
        u32 old_v = rd_u32_le(mp_ld[i].stock);
        u32 new_v = rd_u32_le(mp_ld[i].changed);
        if (old_v == 0x4b7u) {
            CHECK(new_v == 0x0d4u, "scr1 write must be 0x4b7 -> 0xd4");
            scr1_writes++;
        } else if (old_v == 0xffffffffu) {
            CHECK((new_v & 0xffff0000u) == 0x02000000u, "icon write must be valid 0x0200xxxx resource ID");
            icon_writes++;
        } else {
            CHECK(0, "unexpected MP_LD stock value");
        }
    }
    CHECK(scr1_writes == 6, "expected 6 scr1=0xd4 leaf writes");
    CHECK(icon_writes == 7, "expected 7 native icon leaf writes");
}

static void test_header_invariants(void) {
    const size_t n_lm = sizeof(mp_lm) / sizeof(mp_lm[0]);
    const size_t n_ld = sizeof(mp_ld) / sizeof(mp_ld[0]);
    CHECK(n_lm <= MP_MAX && n_ld <= MP_MAX, "site count exceeds MP_MAX");
    CHECK(MP_LM_ORDERED == 1, "MP_LM_ORDERED must be 1");
    CHECK(MP_LD == 1, "MP_LD must be 1");

    /* Check guards precede writes, len in 1..16, stock != changed for writes, zero self-overlap */
    for (int which = 0; which < 2; which++) {
        const struct mp_site *arr = which == 0 ? mp_lm : mp_ld;
        size_t n = which == 0 ? n_lm : n_ld;
        int seen_write = 0;
        for (size_t i = 0; i < n; i++) {
            CHECK(arr[i].len >= 1 && arr[i].len <= 16, "site len out of 1..16");
            if (arr[i].kind == 0) {
                CHECK(!seen_write, "guard must appear before writes");
            } else {
                seen_write = 1;
                CHECK(memcmp(arr[i].stock, arr[i].changed, arr[i].len) != 0, "no-op write");
            }
            for (size_t j = i + 1; j < n; j++) {
                u32 s1 = arr[i].off, e1 = arr[i].off + arr[i].len;
                u32 s2 = arr[j].off, e2 = arr[j].off + arr[j].len;
                CHECK(!(s1 < e2 && s2 < e1), "self byte-range overlap detected");
            }
        }
    }
}

int main(void) {
    test_swipe_up_branch();
    test_custom_key_masks();
    test_fn_ordering_and_leaves();
    test_header_invariants();
    printf("test_big6_pro_v1: ALL %d CHECKS PASSED (0 failures)\n", g_checks);
    return 0;
}
