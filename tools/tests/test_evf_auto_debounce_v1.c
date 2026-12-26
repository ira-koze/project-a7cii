/*
 * test_evf_auto_debounce_v1.c — Host + WSL2 QEMU AArch64 unit tests for evf_auto_debounce_c2_v1
 * Includes REAL AArch64 execution of the compiled 148 B AP RX cave (evf_cave.S) under QEMU AArch64!
 */
#define HOST_TEST 1
#define EVF_INLINE_HOST_POOL 1
#define UXMB_HOST_HOOK 1

#include <stdio.h>
#include <string.h>
#include <stdlib.h>

#define EVF_NLABELS 6u
static const unsigned int EVF_ALIASES[5] = { 210u, 211u, 212u, 213u, 214u };

#include "ux_toast_bus.h"

static struct ux_toast_bus g_bus;
volatile struct ux_toast_bus *ux_host_get_bus(ux_u64 appfw_base) {
    (void)appfw_base;
    return &g_bus;
}

#include "evf_auto_debounce_block.c"

#if defined(__aarch64__) && defined(__linux__)
#include <sys/mman.h>
#include "evf_cave_bytes.h"
#endif

static int g_pass = 0, g_fail = 0;
#define CHK(cond, msg) do { \
    if (cond) { g_pass++; } \
    else { g_fail++; fprintf(stderr, "FAIL: %s (line %d)\n", msg, __LINE__); } \
} while (0)

struct sim_evf_hw {
    u32 raw_eye;
    u32 eye_on_commits;
    u32 wakes;
};

static u32 sim_raw_eye(void *v) { return ((struct sim_evf_hw *)v)->raw_eye; }
static void sim_commit_on(void *v) { ((struct sim_evf_hw *)v)->eye_on_commits++; }
static u32 g_wake_cnt = 0;
static void sim_wake(volatile struct data *d) { (void)d; g_wake_cnt++; }

/* Exact Ver. 2.01 0x25fbaf4..0x25fbbcc decision truth model:
 * returns 0=EVF, 1=LCD */
static int sony_display_decider(u32 w25_effective, int eye_near, int lcd_open) {
    if (w25_effective == 7u) return 1; /* Monitor / LCD-Only (0x25fbb94) */
    if (w25_effective == 2u) {         /* Auto:2 (0x25fbba8): ignores lcd_open! */
        return eye_near ? 0 : 1;
    }
    /* Auto:1 (w25=0/1 @ 0x25fbb38): locks LCD when lcd_open==1 (0x25fbb74 cbnz w21)! */
    if (!eye_near) return 1;
    if (lcd_open) return 1;
    return 0;
}

#if defined(__aarch64__) && defined(__linux__)
static u32 call_decider_a64(u8 *arena, u32 stock_w25) {
    u64 entry = (u64)(arena + EVF_CAVE_TRAMP_DECIDER);
    u32 out_w25 = 0;
    __asm__ volatile(
        "mov w25, %w[in_w25]\n\t"
        "blr %[fn]\n\t"
        "mov %w[out_w25], w0\n\t"
        : [out_w25] "=r"(out_w25)
        : [in_w25] "r"(stock_w25), [fn] "r"(entry)
        : "x0","x13","x14","x15","x16","x17","x25","x30","cc","memory"
    );
    return out_w25;
}

/* Real AArch64 execution of the assembled evf_cave.S machine code inside QEMU AArch64! */
static void test_real_aarch64_cave(void) {
    size_t span = 0x05AF0000UL;
    u8 *arena = (u8 *)mmap(NULL, span, PROT_NONE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    CHK(arena != MAP_FAILED, "AArch64 cave arena mmap");
    if (arena == MAP_FAILED) return;

    CHK(mprotect(arena + 0x1655000UL, 0x1000, PROT_READ | PROT_WRITE | PROT_EXEC) == 0, "cave page RWX");
    CHK(mprotect(arena + 0x25fb000UL, 0x1000, PROT_READ | PROT_WRITE | PROT_EXEC) == 0, "ret stub page RWX");
    CHK(mprotect(arena + 0x5ae9000UL, 0x1000, PROT_READ | PROT_WRITE) == 0, "leaf page RW");

    /* Copy exact compiled evf_cave.S bytes to arena + 0x1655e00 */
    memcpy(arena + 0x1655E00UL, EVF_CAVE_BYTES, sizeof(EVF_CAVE_BYTES));

    /* Place tiny AArch64 epilogue at arena + 0x25fbaf8: `mov w0, w25; ret` (0x2a1903e0, 0xd65f03c0) */
    u32 *ret_stub = (u32 *)(arena + 0x25fbaf8UL);
    ret_stub[0] = 0x2A1903E0u; /* mov w0, w25 */
    ret_stub[1] = 0xD65F03C0u; /* ret */

    __builtin___clear_cache((char *)(arena + 0x1655E00UL), (char *)(arena + 0x1655E00UL + sizeof(EVF_CAVE_BYTES)));
    __builtin___clear_cache((char *)ret_stub, (char *)(ret_stub + 2));

    u64 *leaf_avail_slot = (u64 *)(arena + 0x05AE9440UL + 0xA8UL);

    /* Case A: L37 NOT loaded (stock non-4KB-aligned fn_avail ptr) -> w25 untouched! */
    *leaf_avail_slot = (u64)(arena + 0x1B88E28UL);
    CHK(call_decider_a64(arena, 1u) == 1u, "AArch64 cave fallback: L37 absent keeps stock w25=1 (Auto:1)");
    CHK(call_decider_a64(arena, 6u) == 6u, "AArch64 cave fallback: L37 absent keeps stock w25=6 (VF)");

    /* Case B: L37 loaded (4KB-aligned block with magic 'WEVF' + data page) */
    u8 *blk_pg = (u8 *)mmap(NULL, 0x2000, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    CHK(blk_pg != MAP_FAILED, "fake L37 blk+data mmap");
    struct hdr *fh = (struct hdr *)blk_pg;
    struct data *fd = (struct data *)(blk_pg + 0x1000);
    memset(fh, 0, sizeof *fh);
    memset(fd, 0, sizeof *fd);
    fh->magic = EVF_MAGIC;
    fh->version = 1u;
    fh->base = (u64)arena;
    fh->data = (u64)fd;
    *leaf_avail_slot = (u64)blk_pg + 0x40UL;

    /* Mode 0 (Auto:1 Stock, w25_override=0) */
    fd->w25_override = evf_w25_for_mode(0u);
    u32 r0 = call_decider_a64(arena, 1u);
    CHK(r0 == 1u && sony_display_decider(r0, 1, 1) == 1 && sony_display_decider(r0, 1, 0) == 0,
        "AArch64 cave Auto:1: LCD-open locks LCD, LCD-closed uses EVF");

    /* Mode 1 (Auto:2 Always-Ready EVF, w25_override=2) */
    fd->w25_override = evf_w25_for_mode(1u);
    u32 r1 = call_decider_a64(arena, 1u);
    CHK(r1 == 2u && sony_display_decider(r1, 1, 1) == 0 && sony_display_decider(r1, 0, 1) == 1,
        "AArch64 cave Auto:2: LCD-open + eye switches to EVF immediately!");

    /* Mode 4 (LCD-Only Lock, w25_override=7) */
    fd->w25_override = evf_w25_for_mode(4u);
    u32 r4 = call_decider_a64(arena, 1u);
    CHK(r4 == 7u && sony_display_decider(r4, 1, 0) == 1 && sony_display_decider(r4, 1, 1) == 1,
        "AArch64 cave LCD-Only: forces LCD even with eye near & LCD closed");

    /* Case C: Bad magic -> fail closed to stock w25! */
    fh->magic = 0xDEADBEEFu;
    CHK(call_decider_a64(arena, 1u) == 1u, "AArch64 cave bad magic falls back safely to stock w25=1");

    munmap(blk_pg, 0x2000);
    munmap(arena, span);
}
#endif

int main(void) {
    struct data d;
    struct sim_evf_hw hw;
    memset(&d, 0, sizeof d);
    memset(&hw, 0, sizeof hw);
    struct evf_deb_eval_ops ops = { sim_raw_eye, sim_commit_on };

    /* 1. Mode & alias mapping */
    CHK(evf_mode_from_alias(210u) == 0u && evf_w25_for_mode(0u) == 0u && evf_debounce_for_mode(0u) == 0u, "mode 0 Auto:1");
    CHK(evf_mode_from_alias(211u) == 1u && evf_w25_for_mode(1u) == 2u && evf_debounce_for_mode(1u) == 0u, "mode 1 Auto:2");
    CHK(evf_mode_from_alias(212u) == 2u && evf_w25_for_mode(2u) == 0u && evf_debounce_for_mode(2u) == 500u, "mode 2 Auto:1+500ms");
    CHK(evf_mode_from_alias(213u) == 3u && evf_w25_for_mode(3u) == 2u && evf_debounce_for_mode(3u) == 500u, "mode 3 Auto:2+500ms");
    CHK(evf_mode_from_alias(214u) == 4u && evf_w25_for_mode(4u) == 7u && evf_debounce_for_mode(4u) == 0u, "mode 4 LCD-Only");
    CHK(evf_mode_from_alias(999u) == 99u, "invalid alias rejected");

    /* 1a. Wave 35 Un-Grey availability rule: enabled in Stills & Movie idle; greyed ONLY during REC 1..3! */
    CHK(evf_avail_for_rec(0u, 0u, 0u) == 0u, "evf_avail enabled in idle Stills/Movie (0,0,0)");
    CHK(evf_avail_for_rec(4u, 0u, 0u) == 0u, "evf_avail enabled outside REC 1..3");
    CHK(evf_avail_for_rec(1u, 0u, 0u) == 1u && evf_avail_for_rec(0u, 2u, 0u) == 1u && evf_avail_for_rec(0u, 0u, 3u) == 1u,
        "evf_avail greyed out ONLY during active Movie REC (1..3)");

    /* 1b. Display decider truth table across Auto:1, Auto:2, LCD-Only */
    CHK(sony_display_decider(1u, 1, 1) == 1 && sony_display_decider(1u, 1, 0) == 0, "Auto:1 LCD-open lock truth");
    CHK(sony_display_decider(2u, 1, 1) == 0 && sony_display_decider(2u, 0, 1) == 1, "Auto:2 Always-Ready EVF truth");
    CHK(sony_display_decider(7u, 1, 0) == 1 && sony_display_decider(7u, 1, 1) == 1, "LCD-Only Lock truth");

    /* 2. Instant mode (debounce=0): EYE_CONTACT_ON returns 0 (passthrough) */
    d.debounce_ms = 0u;
    CHK(evf_on_eye_contact_on(&d, sim_wake) == 0 && g_wake_cnt == 0u, "debounce=0 passes through immediately");

    /* 3. Chest-brush cancel (<500 ms): ON -> OFF -> worker sees cancelled! */
    d.debounce_ms = 500u;
    hw.raw_eye = 1u;
    CHK(evf_on_eye_contact_on(&d, sim_wake) == 1 && d.eye_pending == 1u && g_wake_cnt == 1u, "debounce=500 suppresses initial ON");
    u32 seq1 = d.eye_seq;
    evf_on_eye_contact_off(&d); /* chest brush ends at 120ms */
    CHK(d.eye_pending == 0u && d.eye_seq != seq1, "EYE_CONTACT_OFF cancels pending debounce");
    CHK(evf_finish_debounce(&d, seq1, &ops, &hw) == 1u && hw.eye_on_commits == 0u, "cancelled chest-brush triggers ZERO EVF switch");

    /* 4. Stale HW sensor abort (raw_eye == 0 at 500ms): aborted without EVF switch */
    hw.raw_eye = 0u;
    CHK(evf_on_eye_contact_on(&d, sim_wake) == 1, "ON armed for stale-sensor test");
    u32 seq2 = d.eye_seq;
    CHK(evf_finish_debounce(&d, seq2, &ops, &hw) == 1u && hw.eye_on_commits == 0u && d.aborted_raw0 == 1u,
        "raw sensor == 0 aborts EVF switch cleanly");

    /* 5. Sustained eye contact (>=500 ms, raw_eye == 1, seq unchanged): COMMITS! */
    hw.raw_eye = 1u;
    CHK(evf_on_eye_contact_on(&d, sim_wake) == 1, "ON armed for sustained eye test");
    u32 seq3 = d.eye_seq;
    CHK(evf_finish_debounce(&d, seq3, &ops, &hw) == 2u && hw.eye_on_commits == 1u && d.committed_cnt == 1u && d.eye_pending == 0u,
        "sustained 500ms eye contact with raw==1 commits EVF switch");

    /* 6. Rapid double-brush: first seq superseded by second seq */
    CHK(evf_on_eye_contact_on(&d, sim_wake) == 1, "brush #1");
    u32 seq_a = d.eye_seq;
    evf_on_eye_contact_off(&d);
    CHK(evf_on_eye_contact_on(&d, sim_wake) == 1, "brush #2 (genuine)");
    u32 seq_b = d.eye_seq;
    CHK(evf_finish_debounce(&d, seq_a, &ops, &hw) == 1u && hw.eye_on_commits == 1u, "stale seq_a does not fire");
    CHK(evf_finish_debounce(&d, seq_b, &ops, &hw) == 2u && hw.eye_on_commits == 2u, "fresh seq_b commits cleanly");

    /* 7. Put-Back stop_req aborts any in-flight debounce */
    CHK(evf_on_eye_contact_on(&d, sim_wake) == 1, "in-flight before putback");
    u32 seq_pb = d.eye_seq;
    d.stop_req = 1u;
    CHK(evf_finish_debounce(&d, seq_pb, &ops, &hw) == 1u && hw.eye_on_commits == 2u, "stop_req aborts cleanly");

    /* 8. UXMB v1 toast verification */
    memset(&g_bus, 0, sizeof g_bus);
    CHK(ux_post_toast(0x100000ULL, UX_SRC_EVF, UX_PRIO_ACTION, evf_toast_accent(3u), 1500u, UX_TF_REPLACE_SRC, evf_toast_text(3u)) == 1,
        "UXMB toast Auto:2 + 500ms");
    CHK(strstr(g_bus.slots[0].text, "AUTO:2 + 500MS") != NULL && g_bus.slots[0].accent == UX_ACCENT_CYAN, "toast text/accent");

#if defined(__aarch64__) && defined(__linux__)
    test_real_aarch64_cave();
#endif

    printf("test_evf_auto_debounce_v1: PASS=%d FAIL=%d\n", g_pass, g_fail);
    return g_fail ? 1 : 0;
}
