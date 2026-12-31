/*
 * test_af_spot_custom_v1.c — Host + WSL2 QEMU AArch64 unit tests for af_spot_custom_c2_v1
 * Includes REAL AArch64 execution of the compiled 108 B AP Reticle cave (af_reticle_cave.S) under QEMU!
 */
#define HOST_TEST 1
#define AFSPOT_INLINE_HOST_POOL 1
#define UXMB_HOST_HOOK 1

#include <stdio.h>
#include <string.h>
#include <stdlib.h>

#define AFSPOT_NLABELS 7u
static const unsigned int AFSPOT_ALIASES[6] = { 3319u, 3320u, 3321u, 3322u, 3323u, 3324u };

#include "ux_toast_bus.h"

static struct ux_toast_bus g_bus;
volatile struct ux_toast_bus *ux_host_get_bus(ux_u64 appfw_base) {
    (void)appfw_base;
    return &g_bus;
}

#include "af_spot_custom_block.c"

#if defined(__aarch64__) && defined(__linux__)
#include <sys/mman.h>
#include "af_reticle_cave_bytes.h"
#ifdef AF_HAS_PIC_BLOCK_TEST
#include "af_pic_block_bytes.h"
#endif
#endif

static int g_pass = 0, g_fail = 0;
#define CHK(cond, msg) do { \
    if (cond) { g_pass++; } \
    else { g_fail++; fprintf(stderr, "FAIL: %s (line %d)\n", msg, __LINE__); } \
} while (0)

struct sim_af_cp {
    u8 reg64[64];
    u64 last_addr;
    u32 writes;
    int fail_next;
};

static int sim_wr(void *vctx, u64 addr, const u8 in64[64]) {
    struct sim_af_cp *s = (struct sim_af_cp *)vctx;
    if (s->fail_next) { s->fail_next = 0; return 0; }
    s->last_addr = addr;
    s->writes++;
    memcpy(s->reg64, in64, 64);
    return 1;
}

#if defined(__aarch64__) && defined(__linux__)
/* Real AArch64 execution of the compiled af_reticle_cave.S epilogue trampoline under QEMU! */
static void call_reticle_epilogue_a64(u8 *arena, int *out_hw, int *out_hh, int *out_sz) {
    /* Emulate exact 0x251c34c stack frame right at 0x251c754 (`b 0x01655f00`):
     *   sp == x29, frame size 0x90:
     *     [x29, #0x00] = saved x29, [x29, #0x08] = saved x30 (return to our asm caller!)
     *     [x29, #0x78] = out_hw, x1 = out_hh, [x29, #0x90] = out_sz */
    u64 entry = (u64)(arena + 0x01655F00UL);
    __asm__ volatile(
        "sub sp, sp, #0xA0\n\t"
        "stp x29, x30, [sp, #0x00]\n\t"
        "str %[out_sz], [sp, #0x90]\n\t"
        "str %[out_hw], [sp, #0x78]\n\t"
        "adr x30, 1f\n\t"
        "str x30, [sp, #0x08]\n\t"
        "mov x29, sp\n\t"
        "mov x1, %[out_hh]\n\t"
        "br %[fn]\n\t"
        "1:\n\t"
        "add sp, sp, #0x10\n\t"
        :
        : [out_hw] "r"(out_hw), [out_hh] "r"(out_hh), [out_sz] "r"(out_sz), [fn] "r"(entry)
        : "x1","x14","x15","x16","x17","x30","cc","memory"
    );
}

static void test_real_aarch64_reticle_cave(void) {
    size_t span = 0x05AD0000UL;
    u8 *arena = (u8 *)mmap(NULL, span, PROT_NONE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    CHK(arena != MAP_FAILED, "AArch64 reticle arena mmap");
    if (arena == MAP_FAILED) return;

    CHK(mprotect(arena + 0x01655000UL, 0x1000, PROT_READ | PROT_WRITE | PROT_EXEC) == 0, "reticle cave RWX");
    CHK(mprotect(arena + 0x05AC0000UL, 0x1000, PROT_READ | PROT_WRITE) == 0, "af leaf RW");

    memcpy(arena + 0x01655F00UL, AF_RETICLE_CAVE_BYTES, sizeof(AF_RETICLE_CAVE_BYTES));
    __builtin___clear_cache((char *)(arena + 0x01655F00UL), (char *)(arena + 0x01655F00UL + sizeof(AF_RETICLE_CAVE_BYTES)));

    u64 *leaf_avail_slot = (u64 *)(arena + 0x05AC06D8UL + 0xA8UL);

    /* Case 1: L37 absent (stock non-4KB-aligned ptr) -> untouched stock reticle! */
    *leaf_avail_slot = (u64)(arena + 0x01BF20E0UL);
    int hw = 44, hh = 44, sz = 1;
    call_reticle_epilogue_a64(arena, &hw, &hh, &sz);
    CHK(hw == 44 && hh == 44, "AArch64 reticle fallback: L37 absent preserves stock 44x44");

    /* Case 2: L37 loaded, custom Spot XS (22x24) active -> overrides Spot S/M/L (sz=0..2)! */
    u8 *blk_pg = (u8 *)mmap(NULL, 0x2000, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    CHK(blk_pg != MAP_FAILED, "fake L37 blk+data mmap");
    struct hdr *fh = (struct hdr *)blk_pg;
    struct data *fd = (struct data *)(blk_pg + 0x1000);
    memset(fh, 0, sizeof *fh);
    memset(fd, 0, sizeof *fd);
    fh->magic = AFBX_MAGIC;
    fh->version = 1u;
    fh->base = (u64)arena;
    fh->data = (u64)fd;
    *leaf_avail_slot = (u64)blk_pg + 0x40UL;

    fd->osd_active = 1u;
    fd->osd_half_w = 22u;
    fd->osd_half_h = 24u;
    for (int s = 0; s <= 2; s++) {
        hw = 50; hh = 50; sz = s;
        call_reticle_epilogue_a64(arena, &hw, &hh, &sz);
        CHK(hw == 22 && hh == 24, "AArch64 reticle overrides Spot S/M/L to XS 22x24");
    }

    /* Case 3: Non-Spot size_idx (sz=5 Expand / Zone) -> MUST NOT override! */
    hw = 99; hh = 88; sz = 5;
    call_reticle_epilogue_a64(arena, &hw, &hh, &sz);
    CHK(hw == 99 && hh == 88, "AArch64 reticle preserves non-Spot (sz=5) untouched");

    /* Case 4: Wide Bar 3:1 (134x42) active */
    fd->osd_half_w = 134u;
    fd->osd_half_h = 42u;
    hw = 44; hh = 44; sz = 1;
    call_reticle_epilogue_a64(arena, &hw, &hh, &sz);
    CHK(hw == 134 && hh == 42, "AArch64 reticle overrides Spot M to Wide Bar 134x42");

    /* Case 5: Stock Off (osd_active=0) -> untouched */
    fd->osd_active = 0u;
    hw = 44; hh = 44; sz = 1;
    call_reticle_epilogue_a64(arena, &hw, &hh, &sz);
    CHK(hw == 44 && hh == 44, "AArch64 reticle osd_active=0 preserves stock");

    munmap(blk_pg, 0x2000);
    munmap(arena, span);
}
#endif

int main(void) {
    struct sim_af_cp cp;
    struct data d;
    memset(&cp, 0, sizeof cp);
    memset(&d, 0, sizeof d);
    struct af_dma_ops ops = { sim_wr };

    /* 1. Alias mapping */
    for (u32 i = 0u; i < AFSPOT_NCHOICES; i++) {
        CHK(af_mode_from_alias(AFSPOT_ALIASES[i]) == i, "alias maps cleanly");
    }
    CHK(af_mode_from_alias(1234u) == 99u, "invalid alias rejected");

    /* 2. Apply each custom preset & verify exact CP BOOT RAM struct + AP OSD struct */
    const u16 exp_w[6] = { 0, 14, 79, 90, 28, 10 };
    const u16 exp_h[6] = { 0, 16, 64, 28, 90, 10 };
    for (u32 m = 1u; m < AFSPOT_NCHOICES; m++) {
        CHK(af_apply_tx(&d, m, &ops, &cp) == AF_ERR_OK, "apply custom preset ok");
        CHK(cp.last_addr == CP_AF_BOX_REG_ADDR, "wrote exact W23_AF_BOX_REG @ 0x00115840");
        struct cp_af_box_reg *r = (struct cp_af_box_reg *)cp.reg64;
        CHK(r->magic == AFBX_MAGIC && r->box_w == exp_w[m] && r->box_h == exp_h[m] && r->mode_mask == 7u,
            "CP BOOT RAM reg matches preset");
        CHK(d.osd_active == 1u && d.osd_half_w == AF_PRESETS[m].osd_half_w && d.osd_half_h == AF_PRESETS[m].osd_half_h,
            "AP OSD reticle reg matches preset");
    }

    /* 3. Restore Stock (Off / Put-Back) */
    CHK(af_apply_tx(&d, 0u, &ops, &cp) == AF_ERR_OK, "restore stock ok");
    struct cp_af_box_reg *r0 = (struct cp_af_box_reg *)cp.reg64;
    CHK(r0->magic == 0u && r0->box_w == 0u && r0->box_h == 0u, "CP BOOT RAM reg zeroed on Off");
    CHK(d.osd_active == 0u && d.cur_mode == 0u, "AP OSD cleared on Off");

    /* 4. DMA failure path & UXMB toast */
    cp.fail_next = 1;
    CHK(af_apply_tx(&d, 2u, &ops, &cp) == AF_ERR_DMA_WR && d.osd_active == 0u, "DMA error fails closed without mutating OSD");

    memset(&g_bus, 0, sizeof g_bus);
    CHK(ux_post_toast(0x100000ULL, UX_SRC_AFSPOT, UX_PRIO_ACTION, af_toast_accent(1u), 1500u, UX_TF_REPLACE_SRC, af_toast_text(1u)) == 1,
        "UXMB toast XS");
    CHK(strstr(g_bus.slots[0].text, "XS (14x16)") != NULL && g_bus.slots[0].accent == UX_ACCENT_CYAN, "toast text/accent");

#if defined(__aarch64__) && defined(__linux__)
    test_real_aarch64_reticle_cave();
#ifdef AF_HAS_PIC_BLOCK_TEST
    {
        /* Execute real compiled AArch64 PIC block callbacks (af_avail, af_cond, af_set, af_get)! */
        size_t blen = (sizeof(AF_PIC_BLOCK_BYTES) + 0xfffUL) & ~0xfffUL;
        u8 *blk_pg = (u8 *)mmap(NULL, blen, PROT_READ | PROT_WRITE | PROT_EXEC, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
        u8 *dat_pg = (u8 *)mmap(NULL, 0x1000, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
        CHK(blk_pg != MAP_FAILED && dat_pg != MAP_FAILED, "AArch64 PIC block mmap");
        if (blk_pg != MAP_FAILED && dat_pg != MAP_FAILED) {
            memcpy(blk_pg, AF_PIC_BLOCK_BYTES, sizeof(AF_PIC_BLOCK_BYTES));
            struct hdr *ph = (struct hdr *)blk_pg;
            struct data *pd = (struct data *)dat_pg;
            memset(pd, 0, sizeof *pd);
            ph->base = 0x100000UL;
            ph->data = (u64)pd;
            pd->label = 1u; /* skip live appFw/libObj dlsym in isolated QEMU harness */
            __builtin___clear_cache((char *)blk_pg, (char *)(blk_pg + sizeof(AF_PIC_BLOCK_BYTES)));

            typedef u32 (*u32_fn0_t)(void);
            typedef u32 (*u32_fn1_t)(u32);
            u32_fn0_t fn_avail = (u32_fn0_t)(blk_pg + AF_PIC_OFF_AVAIL);
            u32_fn0_t fn_cond  = (u32_fn0_t)(blk_pg + AF_PIC_OFF_COND);
            u32_fn0_t fn_get   = (u32_fn0_t)(blk_pg + AF_PIC_OFF_GET);
            u32_fn1_t fn_set   = (u32_fn1_t)(blk_pg + AF_PIC_OFF_SET);

            CHK(fn_avail() == 0u, "AArch64 PIC af_avail() returns 0 (enabled, NOT disabled)");
            CHK(fn_cond()  == 1u, "AArch64 PIC af_cond() returns 1 (all 6 rows visible)");
            CHK(fn_get()   == 0u, "AArch64 PIC af_get() defaults to 0 (Off)");
            CHK(fn_set(3u) == 1u && fn_get() == 3u, "AArch64 PIC af_set(3) stages Wide Bar (3:1)");
            CHK(fn_set(5u) == 1u && fn_get() == 5u, "AArch64 PIC af_set(5) stages Micro Spot");
            munmap(blk_pg, blen);
            munmap(dat_pg, 0x1000);
        }
    }
#endif
#endif

    printf("test_af_spot_custom_v1: PASS=%d FAIL=%d\n", g_pass, g_fail);
    return g_fail ? 1 : 0;
}
