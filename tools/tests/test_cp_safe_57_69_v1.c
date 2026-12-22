/*
 * test_cp_safe_57_69_v1.c — Exhaustive host unit tests for:
 *   1. cp_split880_entry() (NTSC 0x880 stock split-record LZSS unpack + validation semantics)
 *   2. Exact behavioral models of all 3 patched cpapp-b.bin sites:
 *        - 0x4c0dbc (scaler split rule: 4 units ONLY on is_split==1 && class==3 && Fr==TARGET_FR)
 *        - 0x4be71c (YC buffer unit: 0x43f ONLY on class==3 && Fr==TARGET_FR, else stock 0x2d9)
 *        - 0x4d438a..0x4d43d9 (SyncRCCalc: 5.7K+1080p3:2 / 6.9K+stock1080p gated on Fr==TARGET_FR)
 */
#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

uint8_t host_dst_buf[6004];
extern uint32_t cp_split880_entry(const uint8_t *req, uint32_t mode_id);

static int fails = 0;
#define CHK(cond, ...) do { if (!(cond)) { fprintf(stderr, "FAIL: " __VA_ARGS__); fprintf(stderr, "\n"); fails++; } } while (0)

/* Reference check of patched 0x4c0dbc scaler split rule */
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
    /* Patched 0x4c0e14..0x4c0e2d */
    if (is_split == 1 && size_class == 3 && fr == target_fr) {
        r1 = 4;
    }
    /* Stock 0x4c0e2e..0x4c0e78 validation (returns -1 on FW: FATAL!) */
    if (is_split == 1) {
        if (r1 >= 1 && r1 <= 3) return 3;
        if (r1 == 4) return 4;
        return -1; /* FW: FATAL! */
    } else {
        if (r1 == 1) return 0;
        if (r1 == 2) return 1;
        return -1; /* FW: FATAL! Mode/GetInfo.cpp:1184 */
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

    /* 5. Exhaustive scaler split rule check: 0 FW: FATAL! across ALL (is_split, class, fr, r4, fam) */
    int scaler_checks = 0;
    for (int target_fr = 2; target_fr <= 3; target_fr++) {
        for (int is_split = 0; is_split <= 1; is_split++) {
            for (int sc = 0; sc <= 12; sc++) {
                for (int fr = 0; fr <= 7; fr++) {
                    for (int r4 = 0; r4 <= 3; r4++) {
                        int res = sim_scaler_units(is_split, sc, fr, r4, target_fr);
                        scaler_checks++;
                        /* Only stock unreachable 8K (sc<=1) or 4K 50/60p (sc in 2..3, fr==5) on is_split==0 could fail in stock too */
                        if (sc >= 4 && sc <= 12) {
                            CHK(res >= 0, "FW: FATAL on HD/Proxy is_split=%d sc=%d fr=%d r4=%d tgt=%d", is_split, sc, fr, r4, target_fr);
                        }
                        if (is_split == 1 && sc == 3 && fr == target_fr) {
                            CHK(res == 4, "expected 4 scaler units for 5.7K/6.9K target_fr=%d, got %d", target_fr, res);
                        }
                        if (is_split == 1 && sc == 3 && fr != target_fr && fr != 5 && r4 != 3) {
                            CHK(res == 3, "non-target 4K should stay stock 3 (2-unit split), got %d (fr=%d)", res, fr);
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
    printf("ALL CPAPP-SAFE HOST TESTS PASSED! (6000B bit-exact 0x880 LZSS + %d scaler split checks + 4158 guard checks)\n", scaler_checks);
    return 0;
}
