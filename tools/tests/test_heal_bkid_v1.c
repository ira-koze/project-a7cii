/*
 * test_heal_bkid_v1.c -- Host x86_64 & WSL2 QEMU AArch64 Unit & Fault-Injection
 *                        Proof for `heal_bkid_c2_v1` (--heal-bkid).
 * SPDX-License-Identifier: GPL-3.0-only
 */
#include <stdio.h>
#include <string.h>

#ifndef HOST_TEST
#define HOST_TEST 1
#endif
#ifndef LEVEL
#define LEVEL 16
#endif
#include "heal_bkid_c2.c"

static int g_pass = 0, g_fail = 0;
#define CHK(c, msg) do { if (c) g_pass++; else { g_fail++; printf("FAIL [L%d]: %s\n", __LINE__, (msg)); } } while (0)

typedef struct {
    u64 base;
    u8  data[64];
    u8  orig[64];
} line_slot_t;

static line_slot_t g_lines[8];
static int g_nlines = 0;
static int g_writes = 0;
static int g_ccache1 = 0;
static char g_out[4096];
static u32  g_out_len = 0;

int host_out_write(const void *buf, u64 len) {
    if (g_out_len + (u32)len < sizeof(g_out)) {
        memcpy(g_out + g_out_len, buf, (size_t)len);
        g_out_len += (u32)len;
        g_out[g_out_len] = '\0';
    }
    return 0;
}

static line_slot_t *find_or_add(u64 base) {
    for (int i = 0; i < g_nlines; i++) if (g_lines[i].base == base) return &g_lines[i];
    line_slot_t *s = &g_lines[g_nlines++];
    s->base = base;
    for (int j = 0; j < 64; j++) s->data[j] = (u8)(0x5Au ^ (u8)j);
    memcpy(s->orig, s->data, 64);
    return s;
}

static void init_mock_cp(const u8 s0[4], const u8 s1[4]) {
    g_nlines = 0; g_writes = 0; g_ccache1 = 0; g_out_len = 0; g_out[0] = '\0';
    for (u32 k = 0; k < HEAL_N_GUARDS; k++) {
        u64 lo = (u64)HEAL_GUARDS[k].address & ~63ULL;
        u32 off = HEAL_GUARDS[k].address - (u32)lo;
        line_slot_t *sl = find_or_add(lo);
        memcpy(sl->data + off, HEAL_GUARDS[k].bytes, HEAL_GUARDS[k].len);
        memcpy(sl->orig + off, HEAL_GUARDS[k].bytes, HEAL_GUARDS[k].len);
    }
    line_slot_t *l0 = find_or_add(SITE0_LINE);
    memcpy(l0->data + SITE0_OFF, s0, 4);
    memcpy(l0->orig, l0->data, 64);
    line_slot_t *l1 = find_or_add(SITE1_LINE);
    memcpy(l1->data + SITE1_OFF, s1, 4);
    memcpy(l1->orig, l1->data, 64);
}

int host_cp_read(u64 base, u32 len, u8 *out) {
    if (len != 64u) return -1;
    for (int i = 0; i < g_nlines; i++) {
        if (g_lines[i].base == base) { memcpy(out, g_lines[i].data, 64); return 0; }
    }
    return -1;
}

int host_cp_write(u64 base, u32 len, const u8 *in) {
    if (len != 64u) return -1;
    g_writes++;
    for (int i = 0; i < g_nlines; i++) {
        if (g_lines[i].base == base) { memcpy(g_lines[i].data, in, 64); return 0; }
    }
    return -1;
}

int host_cp_ccache(int dir, u64 addr, u32 len) {
    (void)addr; (void)len;
    if (dir == 1) g_ccache1++;
    return 0;
}

int main(void) {
    /* Case 1: Clean stock camera -> 0 writes, NOTHING TO DO */
    const u8 stock0[4] = { 0, 0, 0, 0 };
    const u8 stock1[4] = { 0x11, 0x22, 100, 166 };
    init_mock_cp(stock0, stock1);
    heal_bkid_host_run();
    CHK(g_writes == 0, "Stock camera triggers 0 writes");
    CHK(strstr(g_out, "NOTHING TO DO:") != NULL, "Stock camera emits NOTHING TO DO");
    CHK(strstr(g_out, "checks passed: the bytes beside the sites are as expected") != NULL, "Guards passed");
    {
        const char *m = strstr(g_out, "== done, bytes written before this line: ");
        CHK(m != NULL, "CT6 completion trailer present");
        if (m) {
            unsigned long got_off = 0, exp_off = (unsigned long)((m - g_out) + 41);
            sscanf(m + 41, "%lu", &got_off);
            CHK(got_off == exp_off, "CT6 trailer byte count matches ct6_level1_run done.start(1)");
        }
    }

    /* Case 2: Issue #17 pre-v45.0 --precap Mode 4 (AF-ON) + pre-v45.0 --unfilter-lens 15fps (67,67) */
    const u8 dirty0[4] = { 0x10, 0x21, 0x01, 50 };
    const u8 dirty1[4] = { 0x11, 0x22, 67, 67 };
    init_mock_cp(dirty0, dirty1);
    heal_bkid_host_run();
    CHK(g_writes == 2 && g_ccache1 == 2, "Healed both dirty lines + 2 ccache(1) flushes");
    CHK(strstr(g_out, "DONE: every site holds the target bytes") != NULL, "Emits DONE");
    line_slot_t *l0 = find_or_add(SITE0_LINE);
    line_slot_t *l1 = find_or_add(SITE1_LINE);
    CHK(memcmp(l0->data + SITE0_OFF, stock0, 4) == 0, "0x01a53494..97 healed to 00 00 00 00");
    CHK(l1->data[SITE1_OFF + 0] == 0x11 && l1->data[SITE1_OFF + 1] == 0x22 &&
        l1->data[SITE1_OFF + 2] == 100 && l1->data[SITE1_OFF + 3] == 166,
        "0x01ac56d6..d7 healed to 100,166 while preserving d4..d5");
    int ok0 = 1, ok1 = 1;
    for (int i = 0; i < 64; i++) {
        if ((i < (int)SITE0_OFF || i >= (int)SITE0_OFF + 4) && l0->data[i] != l0->orig[i]) ok0 = 0;
        if ((i < (int)SITE1_OFF + 2 || i >= (int)SITE1_OFF + 4) && l1->data[i] != l1->orig[i]) ok1 = 0;
    }
    CHK(ok0 && ok1, "All 60 neighbors on Site 0 and 62 neighbors on Site 1 untouched");

    /* Case 3: Guard mismatch -> refused with 0 writes */
    init_mock_cp(dirty0, dirty1);
    u64 g0_lo = (u64)HEAL_GUARDS[0].address & ~63ULL;
    u32 g0_off = HEAL_GUARDS[0].address - (u32)g0_lo;
    find_or_add(g0_lo)->data[g0_off] ^= 0xFFu;
    heal_bkid_host_run();
    CHK(g_writes == 0, "Guard mismatch stops with 0 writes");
    CHK(strstr(g_out, "nothing is written") != NULL, "Guard mismatch emits refusal");

    /* Case 4: Wild unknown bytes at 0x01a53494 -> refused with 0 writes */
    const u8 wild0[4] = { 0xFF, 0xAA, 0xBB, 0xCC };
    init_mock_cp(wild0, stock1);
    heal_bkid_host_run();
    CHK(g_writes == 0, "Wild out-of-range BKID bytes refused with 0 writes");
    CHK(strstr(g_out, "nothing is written") != NULL, "Wild bytes emit refusal");

    printf("test_heal_bkid_v1: %d passed, %d failed\n", g_pass, g_fail);
    if (g_fail == 0) printf("ALL %d UNIT ASSERTIONS PASSED\n", g_pass);
    return g_fail ? 1 : 0;
}
