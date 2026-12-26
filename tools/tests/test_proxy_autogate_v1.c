/*
 * test_proxy_autogate_v1.c — Host + REAL WSL2 QEMU AArch64 execution tests for proxy_autogate_c2_v1
 */
#include <stdint.h>
#include <stdio.h>
#include <string.h>

typedef uint32_t u32;
typedef uint64_t u64;
typedef uint8_t  u8;

#if defined(__aarch64__) && defined(__linux__)
#include <sys/mman.h>
#include "proxy_autogate_cave_bytes.h"
#endif

static int g_pass = 0, g_fail = 0;
#define CHK(cond, msg) do { \
    if (cond) { g_pass++; } \
    else { g_fail++; fprintf(stderr, "FAIL: %s (line %d)\n", msg, __LINE__); } \
} while (0)

enum { RES_STOCK_OFF = 1, RES_PASS_ON = 2, RES_AUTO_MUTE = 3 };

static int ref_proxy_policy(u32 w0, u32 w3, int has_ff60, u32 ff60_mode, int has_whlab) {
    if (w0 != 0u) return RES_STOCK_OFF;
    if (w3 == 8u || w3 == 9u) return RES_AUTO_MUTE;
    if (w3 <= 2u) return RES_PASS_ON;
    if (w3 != 3u && w3 != 5u && w3 != 7u) return RES_PASS_ON;
    if (has_ff60) {
        if (w3 == 3u) return RES_PASS_ON;
        return (ff60_mode != 0u) ? RES_AUTO_MUTE : RES_PASS_ON;
    }
    if (has_whlab) return RES_AUTO_MUTE;
    return RES_PASS_ON;
}

#if defined(__aarch64__) && defined(__linux__)
struct fake_ff60_hdr {
    u32 magic, version;
    u64 base;
    u64 data;
    u32 e_avail, e_get, e_set, e_commit, rows, nrows;
    u32 e_cond, pad[3];
};

struct fake_wh_hdr {
    u32 magic, version;
    u64 base;
    u64 data;
    u32 tick_off;
    u32 pad[9];
};

static u64 run_proxy_cave_a64(u8 *arena, u32 w0_in, u32 w3_in, int *regs_ok) {
    u64 entry = (u64)(arena + PRXG_TRAMP_PROXY);
    u64 io[8] = {
        (u64)w0_in, 0x1111u, 0x22222222u, (u64)w3_in,
        0x44444444u, 0x55555555u, 0x66666666u, 0x77777777u
    };
    u64 save_in[8];
    memcpy(save_in, io, sizeof(io));
    __asm__ volatile(
        "mov x19, %[io]\n\t"
        "mov x20, %[fn]\n\t"
        "ldp x0, x1, [x19, #0]\n\t"
        "ldp x2, x3, [x19, #16]\n\t"
        "ldp x4, x5, [x19, #32]\n\t"
        "ldp x6, x7, [x19, #48]\n\t"
        "blr x20\n\t"
        "stp x0, x1, [x19, #0]\n\t"
        "stp x2, x3, [x19, #16]\n\t"
        "stp x4, x5, [x19, #32]\n\t"
        "stp x6, x7, [x19, #48]\n\t"
        :
        : [io] "r"(io), [fn] "r"(entry)
        : "x0","x1","x2","x3","x4","x5","x6","x7","x9","x10","x11","x12","x13","x14","x15","x16","x19","x20","x30","cc","memory"
    );
    *regs_ok = (io[1] == save_in[1] && io[2] == save_in[2] && (u32)io[3] == w3_in &&
                io[4] == save_in[4] && io[5] == save_in[5] && io[6] == save_in[6] && io[7] == save_in[7]);
    return io[0];
}

static u64 run_excmgr_cave_a64(u8 *arena, u32 eid_word, u64 *out_x2) {
    u32 slot[4] = { 256u, 0u, eid_word, 0u };
    u64 entry = (u64)(arena + PRXG_TRAMP_EXCMGR);
    u64 tag = 0, x2v = 0;
    __asm__ volatile(
        "mov x1, %[slot]\n\t"
        "mov x2, #0xdead\n\t"
        "blr %[fn]\n\t"
        "mov %[tag], x0\n\t"
        "mov %[x2v], x2\n\t"
        : [tag] "=&r"(tag), [x2v] "=&r"(x2v)
        : [slot] "r"(slot), [fn] "r"(entry)
        : "x0","x1","x2","x30","cc","memory"
    );
    *out_x2 = x2v;
    return tag;
}

static u64 run_excmgr2_cave_a64(u8 *arena, u32 eid_word, u32 decoy_w8, u64 *out_x2) {
    u32 slot[4] = { 256u, eid_word, decoy_w8, 0u };
    u64 entry = (u64)(arena + PRXG_TRAMP_EXCMGR2);
    u64 tag = 0, x2v = 0;
    __asm__ volatile(
        "mov x1, %[slot]\n\t"
        "mov x2, #0xdead\n\t"
        "blr %[fn]\n\t"
        "mov %[tag], x0\n\t"
        "mov %[x2v], x2\n\t"
        : [tag] "=&r"(tag), [x2v] "=&r"(x2v)
        : [slot] "r"(slot), [fn] "r"(entry)
        : "x0","x1","x2","x30","cc","memory"
    );
    *out_x2 = x2v;
    return tag;
}

static void emit_proxy_stub(u32 *p, u32 tag_hi) {
    p[0] = 0x12001C00u;                             /* and w0, w0, #0xff */
    p[1] = 0x52800009u | ((tag_hi & 0xFFFFu) << 5); /* movz w9, #tag_hi */
    p[2] = 0x2A090000u;                             /* orr w0, w0, w9 */
    p[3] = 0xD65F03C0u;                             /* ret */
}

static void test_real_aarch64_cave(void) {
    size_t span = 0x05B00000UL;
    u8 *arena = (u8 *)mmap(NULL, span, PROT_NONE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    CHK(arena != MAP_FAILED, "AArch64 96MB arena mmap");
    if (arena == MAP_FAILED) return;

    CHK(mprotect(arena + 0x01655000UL, 0x2000, PROT_READ | PROT_WRITE | PROT_EXEC) == 0, "cave page RWX");
    CHK(mprotect(arena + 0x03554000UL, 0x2000, PROT_READ | PROT_WRITE | PROT_EXEC) == 0, "proxy stub page RWX");
    CHK(mprotect(arena + 0x02470000UL, 0x2000, PROT_READ | PROT_WRITE | PROT_EXEC) == 0, "excmgr stub page RWX");
    CHK(mprotect(arena + 0x05AA8000UL, 0x1000, PROT_READ | PROT_WRITE) == 0, "ff60 leaf page RW");
    CHK(mprotect(arena + 0x05A05000UL, 0x1000, PROT_READ | PROT_WRITE) == 0, "wh leaf page RW");

    memcpy(arena + PRXG_CAVE_VA, PRXG_CAVE_BYTES, sizeof(PRXG_CAVE_BYTES));
    CHK(*(u32 *)(arena + PRXG_CAVE_VA) == 0x47585250u, "cave header magic == 'PRXG'");
    CHK(*(u32 *)(arena + PRXG_CAVE_VA + 4u) == 1u, "cave header version == 1");

    emit_proxy_stub((u32 *)(arena + 0x03554F80UL), 0x1000u);
    emit_proxy_stub((u32 *)(arena + 0x03554F90UL), 0x3000u);
    emit_proxy_stub((u32 *)(arena + 0x03554FA0UL), 0x2000u);
    *(u32 *)(arena + 0x03554EF8UL) = 0x14000000u | (((0x03554F80u - 0x03554EF8u) >> 2) & 0x03FFFFFFu);
    *(u32 *)(arena + 0x03554F00UL) = 0x14000000u | (((0x03554F90u - 0x03554F00u) >> 2) & 0x03FFFFFFu);
    *(u32 *)(arena + 0x03554F3CUL) = 0x14000000u | (((0x03554FA0u - 0x03554F3Cu) >> 2) & 0x03FFFFFFu);

    u32 *exc_cont = (u32 *)(arena + 0x02470F50UL);
    exc_cont[0] = 0x52800020u;
    exc_cont[1] = 0xD65F03C0u;
    u32 *exc_ret  = (u32 *)(arena + 0x02471050UL);
    exc_ret[0]  = 0x52800040u;
    exc_ret[1]  = 0xD65F03C0u;

    u32 *exc2_cont = (u32 *)(arena + 0x02470E50UL);
    exc2_cont[0] = 0x52800060u; /* mov w0, #3 */
    exc2_cont[1] = 0xD65F03C0u;
    u32 *exc2_ret  = (u32 *)(arena + 0x02470F00UL);
    exc2_ret[0]  = 0x52800080u; /* mov w0, #4 */
    exc2_ret[1]  = 0xD65F03C0u;

    __builtin___clear_cache((char *)(arena + PRXG_CAVE_VA), (char *)(arena + PRXG_CAVE_VA + sizeof(PRXG_CAVE_BYTES)));
    __builtin___clear_cache((char *)(arena + 0x03554EF0UL), (char *)(arena + 0x03554FC0UL));
    __builtin___clear_cache((char *)(arena + 0x02470E48UL), (char *)(arena + 0x02471060UL));

    u64 *ff60_slot = (u64 *)(arena + 0x05AA80B0UL + 0xA8UL);
    u64 *wh_slot   = (u64 *)(arena + 0x05A053E0UL + 0xA8UL);

    u8 *ff_pg = (u8 *)mmap(NULL, 0x2000, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    u8 *wh_pg = (u8 *)mmap(NULL, 0x2000, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    CHK(ff_pg != MAP_FAILED && wh_pg != MAP_FAILED, "mock peer blocks mmap");

    struct fake_ff60_hdr *ffh = (struct fake_ff60_hdr *)ff_pg;
    u32 *ffd = (u32 *)(ff_pg + 0x1000);
    struct fake_wh_hdr *whh = (struct fake_wh_hdr *)wh_pg;
    u32 *whd = (u32 *)(wh_pg + 0x1000);

    const u32 fps_vals[] = { 0u, 1u, 2u, 3u, 4u, 5u, 6u, 7u, 8u, 9u, 10u };
    const size_t nfps = sizeof(fps_vals) / sizeof(fps_vals[0]);

    /* Scenario 1: NO peers loaded */
    *ff60_slot = (u64)(arena + 0x01C01234UL);
    *wh_slot   = (u64)(arena + 0x01B84748UL);
    for (u32 w0 = 0u; w0 <= 2u; w0++) {
        for (size_t i = 0; i < nfps; i++) {
            int regs_ok = 0;
            u64 r = run_proxy_cave_a64(arena, w0, fps_vals[i], &regs_ok);
            int exp = ref_proxy_policy(w0, fps_vals[i], 0, 0u, 0);
            u64 exp_r = (exp == RES_STOCK_OFF) ? (0x1000u | w0)
                      : (exp == RES_PASS_ON)   ? (0x2000u | 0u)
                                               : (0x3000u | 1u);
            CHK(regs_ok && r == exp_r, "A64 Scenario 1 (no peers)");
        }
    }

    /* Scenario 2: Flagship --mode multi (ff60p v2 + WHAL) */
    memset(ffh, 0, sizeof *ffh); memset(ffd, 0, 0x1000);
    ffh->magic = 0x50303646u; ffh->version = 2u; ffh->base = (u64)arena; ffh->data = (u64)ffd; ffh->e_avail = 0x40u;
    memset(whh, 0, sizeof *whh); memset(whd, 0, 0x1000);
    whh->magic = 0x4C414857u; whh->version = 1u; whh->base = (u64)arena; whh->data = (u64)whd; whh->tick_off = 0x40u;
    *ff60_slot = (u64)ff_pg + 0x40u;
    *wh_slot   = (u64)wh_pg + 0x40u;
    for (u32 mode = 0u; mode <= 3u; mode++) {
        ffd[9] = mode;
        for (size_t i = 0; i < nfps; i++) {
            int regs_ok = 0;
            u64 r = run_proxy_cave_a64(arena, 0u, fps_vals[i], &regs_ok);
            int exp = ref_proxy_policy(0u, fps_vals[i], 1, mode, 1);
            u64 exp_r = (exp == RES_PASS_ON) ? 0x2000u : 0x3001u;
            CHK(regs_ok && r == exp_r, "A64 Scenario 2 (Flagship ff60p v2 + WHAL)");
        }
    }

    /* Scenario 2b: ff60p v1 ABI */
    ffh->version = 1u; ffd[9] = 0u; ffd[3] = 2u;
    {
        int ok1 = 0, ok2 = 0;
        CHK(run_proxy_cave_a64(arena, 0u, 7u, &ok1) == 0x3001u && ok1, "A64 ff60p v1 mode=2 60p auto-mute");
        ffd[3] = 0u;
        CHK(run_proxy_cave_a64(arena, 0u, 7u, &ok2) == 0x2000u && ok2, "A64 ff60p v1 mode=0 60p pass ON");
    }

    /* Scenario 2c: ff60p v2 belt-and-suspenders avcam_mode (+0x4c = ffd[19]) auto-mute even if cur_mode==0 */
    ffh->version = 2u; ffd[9] = 0u; ffd[19] = 1u;
    {
        int ok1 = 0, ok2 = 0, ok3 = 0, ok4 = 0, ok5 = 0;
        CHK(run_proxy_cave_a64(arena, 0u, 5u, &ok1) == 0x3001u && ok1, "A64 ff60p v2 avcam_mode=1 50p auto-mute");
        CHK(run_proxy_cave_a64(arena, 0u, 7u, &ok2) == 0x3001u && ok2, "A64 ff60p v2 avcam_mode=1 60p auto-mute");
        CHK(run_proxy_cave_a64(arena, 0u, 0u, &ok3) == 0x2000u && ok3, "A64 ff60p v2 avcam_mode=1 24p pass ON");
        CHK(run_proxy_cave_a64(arena, 0u, 3u, &ok4) == 0x2000u && ok4, "A64 ff60p v2 avcam_mode=1 30p pass ON");
        ffd[19] = 0u;
        CHK(run_proxy_cave_a64(arena, 0u, 7u, &ok5) == 0x2000u && ok5, "A64 ff60p v2 cur_mode=0 & avcam_mode=0 60p pass ON");
    }

    /* Scenario 3: menus-only Lab (NO ff60p, WHAL Lab loaded) */
    *ff60_slot = (u64)(arena + 0x01C01234UL);
    *wh_slot   = (u64)wh_pg + 0x40u;
    for (size_t i = 0; i < nfps; i++) {
        int regs_ok = 0;
        u64 r = run_proxy_cave_a64(arena, 0u, fps_vals[i], &regs_ok);
        int exp = ref_proxy_policy(0u, fps_vals[i], 0, 0u, 1);
        u64 exp_r = (exp == RES_PASS_ON) ? 0x2000u : 0x3001u;
        CHK(regs_ok && r == exp_r, "A64 Scenario 3 (menus-only Lab WHAL)");
    }

    /* Scenario 4: Bad magic fail-closed */
    ffh->magic = 0xDEADBEEFu; ffh->version = 2u; ffd[9] = 2u;
    whh->magic = 0xBAD0BEEFu;
    *ff60_slot = (u64)ff_pg + 0x40u;
    *wh_slot   = (u64)wh_pg + 0x40u;
    {
        int ok1 = 0, ok2 = 0;
        CHK(run_proxy_cave_a64(arena, 0u, 7u, &ok1) == 0x2000u && ok1, "A64 bad magic 60p fails closed");
        CHK(run_proxy_cave_a64(arena, 0u, 9u, &ok2) == 0x3001u && ok2, "A64 bad magic 120p still auto-mutes");
    }

    /* Scenario 5: Hook 2 ExcMgr::run_exclusion INT_MIN guard */
    {
        u64 x2v = 0;
        CHK(run_excmgr_cave_a64(arena, 0x000014FFu, &x2v) == 1u && x2v == 0x000014FFu, "A64 ExcMgr valid eid=0x14ff");
        CHK(run_excmgr_cave_a64(arena, 0x00000000u, &x2v) == 1u && x2v == 0u, "A64 ExcMgr valid eid=0");
        CHK(run_excmgr_cave_a64(arena, 0x80000000u, &x2v) == 2u, "A64 ExcMgr INT_MIN cleanly skipped");
        CHK(run_excmgr_cave_a64(arena, 0xFFFFFFFFu, &x2v) == 2u, "A64 ExcMgr -1 cleanly skipped");
    }

    /* Scenario 6: Hook 3 ExcMgr twin helper 0x02470e18 INT_MIN guard ([x1, #4]) */
    {
        u64 x2v = 0;
        CHK(run_excmgr2_cave_a64(arena, 0x000014FFu, 0x80000000u, &x2v) == 3u && x2v == 0x000014FFu, "A64 ExcMgr2 valid eid=0x14ff (ignores decoy +8)");
        CHK(run_excmgr2_cave_a64(arena, 0x00000000u, 0x80000000u, &x2v) == 3u && x2v == 0u, "A64 ExcMgr2 valid eid=0");
        CHK(run_excmgr2_cave_a64(arena, 0x80000000u, 0x000014FFu, &x2v) == 4u, "A64 ExcMgr2 INT_MIN cleanly skipped");
        CHK(run_excmgr2_cave_a64(arena, 0xFFFFFFFFu, 0x00000001u, &x2v) == 4u, "A64 ExcMgr2 -1 cleanly skipped");
    }

    munmap(ff_pg, 0x2000);
    munmap(wh_pg, 0x2000);
    munmap(arena, span);
}
#endif

int main(void) {
    CHK(ref_proxy_policy(1u, 9u, 0, 0u, 0) == RES_STOCK_OFF, "Proxy OFF passthrough");
    CHK(ref_proxy_policy(2u, 9u, 0, 0u, 0) == RES_STOCK_OFF, "Proxy INVALID passthrough");
    CHK(ref_proxy_policy(0u, 8u, 0, 0u, 0) == RES_AUTO_MUTE, "100p PAL auto-mutes");
    CHK(ref_proxy_policy(0u, 9u, 0, 0u, 0) == RES_AUTO_MUTE, "119.88p NTSC auto-mutes");
    CHK(ref_proxy_policy(0u, 0u, 1, 2u, 1) == RES_PASS_ON,   "23.98p OG preserves Proxy");
    CHK(ref_proxy_policy(0u, 1u, 1, 2u, 1) == RES_PASS_ON,   "24.00p OG preserves Proxy");
    CHK(ref_proxy_policy(0u, 2u, 1, 2u, 1) == RES_PASS_ON,   "25.00p OG preserves Proxy");
    CHK(ref_proxy_policy(0u, 7u, 1, 0u, 1) == RES_PASS_ON,   "Flagship S35 60p preserves Proxy");
    CHK(ref_proxy_policy(0u, 7u, 1, 1u, 1) == RES_AUTO_MUTE, "Flagship FF 16:9 60p auto-mutes");
    CHK(ref_proxy_policy(0u, 7u, 1, 2u, 1) == RES_AUTO_MUTE, "Flagship FF 3:2 OG 60p 2CORE auto-mutes");
    CHK(ref_proxy_policy(0u, 7u, 1, 3u, 1) == RES_AUTO_MUTE, "Flagship FF 2.40 60p auto-mutes");
    CHK(ref_proxy_policy(0u, 3u, 1, 2u, 1) == RES_PASS_ON,   "Flagship 30p preserves Proxy");
    CHK(ref_proxy_policy(0u, 3u, 0, 0u, 1) == RES_AUTO_MUTE, "Lab menus-only 30p auto-mutes");
    CHK(ref_proxy_policy(0u, 5u, 0, 0u, 1) == RES_AUTO_MUTE, "Lab menus-only 50p auto-mutes");
    CHK(ref_proxy_policy(0u, 7u, 0, 0u, 1) == RES_AUTO_MUTE, "Lab menus-only 60p auto-mutes");
    CHK(ref_proxy_policy(0u, 7u, 0, 0u, 0) == RES_PASS_ON,   "Plain menus-only stock 60p preserves Proxy");

#if defined(__aarch64__) && defined(__linux__)
    test_real_aarch64_cave();
#endif

    printf("proxy_autogate_v1 tests: %d passed, %d failed\n", g_pass, g_fail);
    return g_fail ? 1 : 0;
}
