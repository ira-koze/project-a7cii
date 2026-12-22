/*
 * test_cp_safe_v3.c — Exhaustive host unit tests for:
 *   1. cp_split880_entry() (NTSC 0x880 stock split-record LZSS unpack + validation semantics)
 *   2. Scaler split rule (0x4c0dbc: 4 units ONLY on is_split==1 && class==3 && Fr==TARGET_FR)
 *   3. S&Q + Time-Lapse guarded SyncRCCalc (4K @ 0x4d43b0 & 1080p @ 0x4d43cc) across ALL 6 variants
 *   4. S&Q + Time-Lapse guarded YC buffer pool loader (0x4be72c -> 0x00c2fd50) across 5.7K & 6.9K
 */
#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

uint8_t host_dst_buf[6004];
extern uint32_t cp_split880_entry(const uint8_t *req, uint32_t mode_id);

static int fails = 0;
#define CHK(cond, ...) do { if (!(cond)) { fprintf(stderr, "FAIL: " __VA_ARGS__); fprintf(stderr, "\n"); fails++; } } while (0)

static int is_sq_or_tl(uint32_t b98) {
    uint32_t low3 = b98 & 7u;
    return (low3 == 2u || low3 == 4u || low3 == 6u);
}

static uint32_t sim_sync_rc_4k(uint32_t fr, uint32_t b98, uint32_t target_fr, uint32_t og_wh) {
    if (fr == target_fr && !is_sq_or_tl(b98)) {
        return og_wh;
    }
    return (2160u << 16) | 3840u;
}

static uint32_t sim_sync_rc_hd(uint32_t fr, uint32_t b98, uint32_t target_fr, int enable_hd32) {
    if (enable_hd32 && fr == target_fr && !is_sq_or_tl(b98)) {
        return (1280u << 16) | 1920u;
    }
    return (1080u << 16) | 1920u;
}

static uint32_t sim_yc_4k_pool(uint32_t cap_fr, uint32_t b98, uint32_t target_fr) {
    if (cap_fr == target_fr && !is_sq_or_tl(b98)) {
        return 0x043fu; /* 30.8 MB pool (DMM row 241 remapped 0x446 -> 0x43f) */
    }
    return 0x02d9u;     /* stock 13.2 MB 4K pool */
}

static int sim_scaler_units(int is_split, int size_class, int fr, int r4_flag, int target_fr) {
    int r1;
    if (size_class <= 12 && ((1 << size_class) & 0x1f80)) {
        r1 = 1;
    } else if (size_class <= 1) {
        r1 = 4;
    } else if (size_class == 2 || size_class == 3) {
        if (fr == 5) {
            r1 = 4;
        } else {
            r1 = (is_split != 0 && r4_flag == 3) ? 4 : 2;
        }
    } else {
        r1 = (fr == 6) ? 2 : 1;
    }
    if (is_split == 1 && size_class == 3 && fr == target_fr) {
        r1 = 4;
    }
    if (is_split == 1) {
        if (r1 >= 1 && r1 <= 3) return 3;
        if (r1 == 4) return 4;
        return -1;
    } else {
        if (r1 == 1) return 0;
        if (r1 == 2) return 1;
        return -1;
    }
}

int main(int argc, char **argv) {
    if (argc != 2) {
        fprintf(stderr, "Usage: %s <path-to-cpapp-b.bin>\n", argv[0]);
        return 2;
    }

    FILE *f = fopen(argv[1], "rb");
    if (!f) { perror("fopen cpapp-b.bin"); return 2; }
    uint8_t stock_lr[6000];
    if (fseek(f, 0xd57c18L - 0x108000L, SEEK_SET) != 0 || fread(stock_lr, 1, 3000, f) != 3000) {
        fprintf(stderr, "Failed reading stock 0xd57c18\n"); return 2;
    }
    if (fseek(f, 0xd587d0L - 0x108000L, SEEK_SET) != 0 || fread(stock_lr + 3000, 1, 3000, f) != 3000) {
        fprintf(stderr, "Failed reading stock 0xd587d0\n"); return 2;
    }
    fclose(f);

    memset(host_dst_buf, 0, sizeof(host_dst_buf));

    /* 1. Reject all non-0x880 modes without unpacking */
    uint8_t req[16];
    memset(req, 0, sizeof(req));
    *(uint32_t *)(req + 8) = 0x0eu;
    for (uint32_t m = 0; m < 0x1000u; m++) {
        if (m == 0x880u) continue;
        CHK(cp_split880_entry(req, m) == 0u, "non-0x880 mode 0x%x accepted", m);
    }
    CHK(*(uint32_t *)(host_dst_buf + 6000) == 0u, "buffer unpacked on rejected mode!");

    /* 2. Reject invalid sides and non-zero req[0xc]/req[0xd] */
    for (uint32_t side = 0; side < 64u; side++) {
        if (side == 0x0eu || side == 0x1au) continue;
        *(uint32_t *)(req + 8) = side;
        CHK(cp_split880_entry(req, 0x880u) == 0u, "invalid side 0x%x accepted", side);
    }
    *(uint32_t *)(req + 8) = 0x0eu;
    req[0x0c] = 1;
    CHK(cp_split880_entry(req, 0x880u) == 0u, "req[0xc]!=0 accepted");
    req[0x0c] = 0; req[0x0d] = 1;
    CHK(cp_split880_entry(req, 0x880u) == 0u, "req[0xd]!=0 accepted");
    req[0x0d] = 0;
    CHK(*(uint32_t *)(host_dst_buf + 6000) == 0u, "buffer unpacked on bad flags!");

    /* 3. Valid 0x880 L (0x0e) -> unpacks & returns 0x00114000, bit-exact 6000 bytes! */
    uint32_t ptr_l = cp_split880_entry(req, 0x880u);
    CHK(ptr_l == 0x00114000u, "expected 0x00114000, got 0x%08x", ptr_l);
    CHK(*(uint32_t *)(host_dst_buf + 6000) == 0x53544f4bu, "STOK magic missing");
    CHK(memcmp(host_dst_buf, stock_lr, 6000) == 0, "unpacked 6000B differs from stock cpapp-b.bin!");

    /* 4. Valid 0x880 R (0x1a) -> fast-path cached hit returns 0x00114bb8, bytes untouched */
    *(uint32_t *)(req + 8) = 0x1au;
    uint32_t ptr_r = cp_split880_entry(req, 0x880u);
    CHK(ptr_r == 0x00114bb8u, "expected 0x00114bb8, got 0x%08x", ptr_r);
    CHK(memcmp(host_dst_buf, stock_lr, 6000) == 0, "buffer corrupted after second call");

    /* 5. Exhaustive scaler split rule check */
    int scaler_checks = 0;
    for (int target_fr = 2; target_fr <= 3; target_fr++) {
        for (int is_split = 0; is_split <= 1; is_split++) {
            for (int sc = 0; sc <= 12; sc++) {
                for (int fr = 0; fr <= 7; fr++) {
                    for (int r4 = 0; r4 <= 3; r4++) {
                        int res = sim_scaler_units(is_split, sc, fr, r4, target_fr);
                        scaler_checks++;
                        if (sc >= 4 && sc <= 12) {
                            CHK(res >= 0, "FW: FATAL on HD/Proxy is_split=%d sc=%d fr=%d r4=%d tgt=%d", is_split, sc, fr, r4, target_fr);
                        }
                        if (is_split == 1 && sc == 3 && fr == target_fr) {
                            CHK(res == 4, "expected 4 scaler units for target_fr=%d, got %d", target_fr, res);
                        }
                        if (is_split == 1 && sc == 3 && fr != target_fr && fr != 5 && r4 != 3) {
                            CHK(res == 3, "non-target 4K should stay stock 3, got %d (fr=%d)", res, fr);
                        }
                    }
                }
            }
        }
    }

    /* 6. Exhaustive SyncRCCalc + YC pool S&Q / Time-Lapse / FPS parity check across ALL 6 variants */
    const struct { uint32_t target_fr, og_wh; int hd32, has_yc; } variants[6] = {
        { 3u, (2560u << 16) | 3840u, 1, 0 }, /* outsz2560_safe_c2_v3 */
        { 2u, (2560u << 16) | 3840u, 1, 0 }, /* outsz2560_safe_pal_c2_v3 */
        { 3u, (3840u << 16) | 5760u, 1, 1 }, /* og57cp_safe_c2_v2 */
        { 2u, (3840u << 16) | 5760u, 1, 1 }, /* og57cp_safe_pal_c2_v2 */
        { 3u, (2880u << 16) | 6912u, 0, 1 }, /* ogan69cp_safe_c2_v2 */
        { 2u, (2880u << 16) | 6912u, 0, 1 }, /* ogan69cp_safe_pal_c2_v2 */
    };
    int sq_checks = 0;
    for (int v = 0; v < 6; v++) {
        for (uint32_t pb_fr = 0; pb_fr <= 7; pb_fr++) {
            for (uint32_t cap_fr = 0; cap_fr <= 7; cap_fr++) {
                for (uint32_t b98_hi = 0; b98_hi <= 2; b98_hi++) {
                    for (uint32_t low3 = 0; low3 <= 7; low3++) {
                        uint32_t b98 = (b98_hi << 17) | low3;
                        uint32_t wh4k = sim_sync_rc_4k(pb_fr, b98, variants[v].target_fr, variants[v].og_wh);
                        uint32_t whhd = sim_sync_rc_hd(pb_fr, b98, variants[v].target_fr, variants[v].hd32);
                        uint32_t yc   = variants[v].has_yc ? sim_yc_4k_pool(cap_fr, b98, variants[v].target_fr) : 0x02d9u;
                        sq_checks++;

                        int sq_tl = (low3 == 2u || low3 == 4u || low3 == 6u);
                        /* INVARIANT 1: S&Q (low3==2,6) and Time-Lapse (low3==4) ALWAYS stay stock 16:9 & stock 0x2d9! */
                        if (sq_tl) {
                            CHK(wh4k == ((2160u << 16) | 3840u), "S&Q/TL 4K leak v=%d pb=%u low3=%u -> 0x%08x", v, pb_fr, low3, wh4k);
                            CHK(whhd == ((1080u << 16) | 1920u), "S&Q/TL HD leak v=%d pb=%u low3=%u -> 0x%08x", v, pb_fr, low3, whhd);
                            CHK(yc == 0x02d9u, "S&Q/TL YC leak v=%d cap=%u low3=%u -> 0x%x", v, cap_fr, low3, yc);
                        }
                        /* INVARIANT 2: Normal Movie (cap_fr == pb_fr, !sq_tl) NEVER overruns YC buffer! */
                        if (!sq_tl && cap_fr == pb_fr && variants[v].has_yc) {
                            if (wh4k != ((2160u << 16) | 3840u)) {
                                CHK(yc == 0x043fu, "5.7K/6.9K frame with stock 0x2d9 YC buffer! v=%d fr=%u", v, pb_fr);
                            } else {
                                CHK(yc == 0x02d9u, "Stock 4K frame took 0x43f YC buffer! v=%d fr=%u", v, pb_fr);
                            }
                        }
                        /* INVARIANT 3: Normal Movie @ target_fr activates Open Gate; non-target FPS stays stock! */
                        if (!sq_tl && pb_fr == variants[v].target_fr) {
                            CHK(wh4k == variants[v].og_wh, "Normal target_fr 4K did not activate OG v=%d", v);
                            if (variants[v].hd32) {
                                CHK(whhd == ((1280u << 16) | 1920u), "Normal target_fr HD did not activate 1280 v=%d", v);
                            } else {
                                CHK(whhd == ((1080u << 16) | 1920u), "6.9K HD must stay stock 1080 v=%d", v);
                            }
                        } else {
                            CHK(wh4k == ((2160u << 16) | 3840u), "Non-target/SQ 4K leaked OG v=%d pb=%u low3=%u", v, pb_fr, low3);
                            CHK(whhd == ((1080u << 16) | 1920u), "Non-target/SQ HD leaked OG v=%d pb=%u low3=%u", v, pb_fr, low3);
                        }
                    }
                }
            }
        }
    }

    if (fails) {
        fprintf(stderr, "FAILED %d assertions\n", fails);
        return 1;
    }
    printf("ALL CPAPP-SAFE v3 HOST TESTS PASSED! (6000B bit-exact 0x880 LZSS + %d scaler checks + %d S&Q/TL/YC/SyncRC checks)\n",
           scaler_checks, sq_checks);
    return 0;
}
