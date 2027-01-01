/*
 * test_af_spot_custom_v1.c — Host + WSL2 QEMU AArch64 unit tests for af_spot_custom_c2_v1
 * Includes REAL AArch64 execution of the compiled 116 B AP Reticle cave (af_reticle_cave.S,
 * incl. NULL out_halfH/out_halfW/out_size_idx guards!) + PIC menu callbacks + pure-RAM
 * Focus Area vertical integration (PID 0x4022 ABI & save/auto-switch/restore FSM)!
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

struct sim_fa_hw {
    u32 ready;
    u32 cur_fa;
    u32 cur_ss;
    u32 cur_osd_w;
    u32 cur_osd_h;
    u32 ipc_calls;
    u32 osd_calls;
    int fail_ipc;
};

static void sim_fa_read(void *vctx, struct af_fa_state_snap *out) {
    struct sim_fa_hw *h = (struct sim_fa_hw *)vctx;
    out->ready     = h->ready;
    out->cur_fa    = h->cur_fa;
    out->cur_ss    = h->cur_ss;
    out->cur_osd_w = h->cur_osd_w;
    out->cur_osd_h = h->cur_osd_h;
}

static int sim_fa_set(void *vctx, u32 fa, u32 ss) {
    struct sim_fa_hw *h = (struct sim_fa_hw *)vctx;
    h->ipc_calls++;
    if (h->fail_ipc) return 0;
    h->cur_fa = fa;
    h->cur_ss = ss;
    return 1;
}

static void sim_fa_osd(void *vctx, u32 osd_w, u32 osd_h) {
    struct sim_fa_hw *h = (struct sim_fa_hw *)vctx;
    h->osd_calls++;
    h->cur_osd_w = osd_w;
    h->cur_osd_h = osd_h;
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

    CHK(sizeof(AF_RETICLE_CAVE_BYTES) == 116u, "AArch64 reticle cave exact 116 B <= 128 B");
    memcpy(arena + 0x01655F00UL, AF_RETICLE_CAVE_BYTES, sizeof(AF_RETICLE_CAVE_BYTES));
    __builtin___clear_cache((char *)(arena + 0x01655F00UL), (char *)(arena + 0x01655F00UL + sizeof(AF_RETICLE_CAVE_BYTES)));

    u64 *leaf_avail_slot = (u64 *)(arena + 0x05AC06D8UL + 0xA8UL);

    /* Case 1: L37 absent (stock non-4KB-aligned ptr) -> untouched stock reticle! */
    *leaf_avail_slot = (u64)(arena + 0x01BF20E0UL);
    int hw = 34, hh = 30, sz = 1;
    call_reticle_epilogue_a64(arena, &hw, &hh, &sz);
    CHK(hw == 34 && hh == 30, "AArch64 reticle fallback: L37 absent preserves stock 34x30");

    /* Case 2: L37 loaded, custom Spot XS (14x16) active -> overrides Spot S/M/L (sz=0..2)! */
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
    fd->osd_half_w = 14u;
    fd->osd_half_h = 16u;
    for (int s = 0; s <= 2; s++) {
        hw = 34; hh = 30; sz = s;
        call_reticle_epilogue_a64(arena, &hw, &hh, &sz);
        CHK(hw == 14 && hh == 16, "AArch64 reticle overrides Spot S/M/L to XS 14x16");
    }

    /* Case 3: Non-Spot size_idx (sz=5 Expand / Zone) -> MUST NOT override! */
    hw = 99; hh = 88; sz = 5;
    call_reticle_epilogue_a64(arena, &hw, &hh, &sz);
    CHK(hw == 99 && hh == 88, "AArch64 reticle preserves non-Spot (sz=5) untouched");

    /* Case 4: Wide Bar 3:1 (90x28) active */
    fd->osd_half_w = 90u;
    fd->osd_half_h = 28u;
    hw = 34; hh = 30; sz = 1;
    call_reticle_epilogue_a64(arena, &hw, &hh, &sz);
    CHK(hw == 90 && hh == 28, "AArch64 reticle overrides Spot M to Wide Bar 90x28");

    /* Case 5: Adversarial NULL pointer safety (`cbz x1`, `cbz x17`, `cbz x14`!) */
    hw = 77; hh = 66; sz = 1;
    call_reticle_epilogue_a64(arena, &hw, NULL, &sz);
    CHK(hw == 77, "AArch64 reticle NULL out_halfH (x1==0) safely skips without crash or partial write");
    call_reticle_epilogue_a64(arena, NULL, &hh, &sz);
    CHK(hh == 66, "AArch64 reticle NULL out_halfW safely skips without crash");
    call_reticle_epilogue_a64(arena, &hw, &hh, NULL);
    CHK(hw == 77 && hh == 66, "AArch64 reticle NULL out_size_idx safely skips without crash");

    /* Case 6: Stock Off (osd_active=0) -> untouched */
    fd->osd_active = 0u;
    hw = 34; hh = 30; sz = 1;
    call_reticle_epilogue_a64(arena, &hw, &hh, &sz);
    CHK(hw == 34 && hh == 30, "AArch64 reticle osd_active=0 preserves stock");

    munmap(blk_pg, 0x2000);
    munmap(arena, span);
}
#endif

static void test_focus_area_vertical_integration(void) {
    /* 1. PID 0x4022 input packet construction & assert-safety clamping */
    struct af_pid4022_in pkt;
    CHK(af_fa_can_send_pid4022(AF_FA_WIDE) == 1 && af_fa_can_send_pid4022(AF_FA_SPOT) == 1 &&
        af_fa_can_send_pid4022(AF_FA_TRACKING) == 1, "valid PID 0x4022 focus areas accepted");
    CHK(af_fa_can_send_pid4022(AF_FA_CUSTOM) == 0 && af_fa_can_send_pid4022(7u) == 0,
        "forbidden FA=5 (Custom assert) and FA>=7 rejected");
    CHK(af_build_pid4022(&pkt, 99u, AF_FA_CUSTOM, 1u, 4u, 0u, 0u, 100u, 100u, 0u, 0u) == 0,
        "af_build_pid4022 rejects FA=5");

    /* Test clamping of dangerous tracking_opt (6, 7, 99), spot_size (>2), orient (>2), zone (>8) */
    CHK(af_build_pid4022(&pkt, 42u, AF_FA_SPOT, 9u, 6u, 5u, 12u, 320u, 240u, 1u, 2u) == 1,
        "af_build_pid4022 succeeds for Spot with sanitized fields");
    CHK(pkt.sub_id == 42u && pkt.focus_area == AF_FA_SPOT && pkt.spot_size == AF_SS_M &&
        pkt.tracking_opt == 4u && pkt.orientation == 0u && pkt.f1c == 0u && pkt.zone_idx == 0u &&
        pkt.spot_x == 320u && pkt.spot_y == 240u && pkt.aspect_a == 1u && pkt.aspect_b == 2u,
        "af_build_pid4022 clamps ss/trk(6->4)/orient/zone and zeroes f1c");
    CHK(af_sanitize_trk_opt(7u) == 4u && af_sanitize_trk_opt(8u) == 8u && af_sanitize_trk_opt(5u) == 5u,
        "af_sanitize_trk_opt blocks 7, keeps 5 and 8");
    u32 pad_or = 0u;
    for (u32 i = 0u; i < 8u; i++) pad_or |= pkt.pad[i];
    CHK(pad_or == 0u, "af_pid4022_in pad[0..7] (+0x4c/+0x50 custom override flags) strictly 0");

    /* 2. Volatile PRM write helper: dual-slot (0x680/0x8B4) vs single-slot (0x2246/0x2247 NULL shadow) */
    volatile u32 v_slot = 0u, s_slot = 0u;
    af_prm_write_pair_u32(&v_slot, &s_slot, 3u);
    CHK(v_slot == 3u && s_slot == 3u, "af_prm_write_pair_u32 writes both val and shadow");
    af_prm_write_pair_u32(&v_slot, (volatile u32 *)0, 28u);
    CHK(v_slot == 28u && s_slot == 3u, "af_prm_write_pair_u32 NULL shadow writes val only");

    /* 3. Auto-switch from Wide -> Spot: M, switch presets, then restore Wide on Off */
    struct data d;
    struct sim_fa_hw hw;
    struct af_fa_ops fops = { sim_fa_read, sim_fa_set, sim_fa_osd };
    memset(&d, 0, sizeof d);
    memset(&hw, 0, sizeof hw);
    hw.ready = 1u; hw.cur_fa = AF_FA_WIDE; hw.cur_ss = AF_SS_S; hw.cur_osd_w = 500u; hw.cur_osd_h = 360u;

    u32 r1 = af_fa_on_select(&d, 1u, &fops, &hw); /* XS (14x16) -> 28x32 */
    CHK(r1 == AF_FA_RES_SWITCHED, "Wide -> XS auto-switches Focus Area to Spot: M");
    CHK(hw.cur_fa == AF_FA_SPOT && hw.cur_ss == AF_SS_M && hw.ipc_calls == 1u, "PID 0x4022 switched to Spot: M");
    CHK(hw.cur_osd_w == 28u && hw.cur_osd_h == 32u, "OSD PRM 0x2246/47 snapped to XS 28x32");
    CHK(d.saved_fa_valid == 1u && d.saved_fa == AF_FA_WIDE && d.saved_osd_w == 500u, "saved original Wide state");
    CHK(strstr(af_toast_text_ex(1u, r1), "SPOT:M") != NULL && af_toast_dur_ms(1u, r1) == 3200u, "auto-switch toast 3200ms");

    u32 r2 = af_fa_on_select(&d, 3u, &fops, &hw); /* Wide Bar (90x28) -> 180x56 */
    CHK(r2 == AF_FA_RES_UNCHANGED && hw.ipc_calls == 2u && hw.cur_fa == AF_FA_SPOT && hw.cur_ss == AF_SS_S,
        "second custom preset toggles Spot M->S via PID 0x4022 so CP reloads ROI immediately");
    CHK(d.fa_reloaded_cnt == 1u, "fa_reloaded_cnt incremented on preset change");
    CHK(hw.cur_osd_w == 180u && hw.cur_osd_h == 56u, "OSD PRM 0x2246/47 snapped to Wide Bar 180x56");
    CHK(d.saved_fa == AF_FA_WIDE, "original saved Wide preserved across preset changes");

    u32 r0 = af_fa_on_select(&d, 0u, &fops, &hw); /* Off -> restore Wide */
    CHK(r0 == AF_FA_RES_RESTORED && hw.cur_fa == AF_FA_WIDE && hw.cur_ss == AF_SS_S && hw.ipc_calls == 3u,
        "Off restores original Wide + Spot S via PID 0x4022");
    CHK(hw.cur_osd_w == 500u && hw.cur_osd_h == 360u && d.saved_fa_valid == 0u, "Off restores original OSD W/H");
    CHK(strstr(af_toast_text_ex(0u, r0), "FOCUS AREA RESTORED") != NULL, "restore toast confirms restoration");

    /* 4. Already in Spot: S -> toggles Spot S->M via PID 0x4022 to force CP ROI reload, restores Spot: S on Off */
    memset(&d, 0, sizeof d);
    memset(&hw, 0, sizeof hw);
    hw.ready = 1u; hw.cur_fa = AF_FA_SPOT; hw.cur_ss = AF_SS_S; hw.cur_osd_w = 38u; hw.cur_osd_h = 38u;
    u32 rs1 = af_fa_on_select(&d, 2u, &fops, &hw); /* XL (79x64) -> 158x128 */
    CHK(rs1 == AF_FA_RES_UNCHANGED && hw.ipc_calls == 1u && hw.cur_ss == AF_SS_M,
        "already in Spot:S toggles to Spot:M via PID 0x4022 so CP reloads XL ROI");
    CHK(hw.cur_osd_w == 158u && hw.cur_osd_h == 128u, "already in Spot snaps OSD to XL 158x128");
    CHK(strstr(af_toast_text_ex(2u, rs1), "ACTIVE") != NULL, "already in Spot shows ACTIVE toast");
    u32 rs0 = af_fa_on_select(&d, 0u, &fops, &hw);
    CHK(rs0 == AF_FA_RES_UNCHANGED && hw.ipc_calls == 2u && hw.cur_ss == AF_SS_S &&
        hw.cur_osd_w == 38u && hw.cur_osd_h == 38u,
        "Off reloads stock Spot: S 38x38 via PID 0x4022 M->S");

    /* 5. Playback/REC deferral -> zero IPC, clear SET FOCUS AREA: SPOT warning toast (3500 ms) */
    memset(&d, 0, sizeof d);
    memset(&hw, 0, sizeof hw);
    hw.ready = 0u; hw.cur_fa = AF_FA_ZONE;
    u32 rd = af_fa_on_select(&d, 5u, &fops, &hw);
    CHK(rd == AF_FA_RES_DEFERRED && hw.ipc_calls == 0u && hw.osd_calls == 0u, "PB/REC defers cleanly with 0 IPC");
    CHK(strstr(af_toast_text_ex(5u, rd), "SET FOCUS AREA: SPOT") != NULL &&
        af_toast_accent_ex(5u, rd) == UX_ACCENT_WARN && af_toast_dur_ms(5u, rd) == 3500u,
        "deferred warning toast text/accent/3500ms");

    /* 6. Level 38 Put-Back restores prior Tracking (6) cleanly */
    memset(&d, 0, sizeof d);
    memset(&hw, 0, sizeof hw);
    hw.ready = 1u; hw.cur_fa = AF_FA_TRACKING; hw.cur_ss = AF_SS_L; hw.cur_osd_w = 98u; hw.cur_osd_h = 82u;
    CHK(af_fa_on_select(&d, 4u, &fops, &hw) == AF_FA_RES_SWITCHED && hw.cur_fa == AF_FA_SPOT,
        "Tracking -> Tall Bar switches to Spot: M");
    CHK(af_fa_on_restore(&d, &fops, &hw) == AF_FA_RES_RESTORED && hw.cur_fa == AF_FA_TRACKING && hw.cur_ss == AF_SS_L,
        "Put-Back restores Tracking + Spot L");
}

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

    /* 2. Apply each custom preset & verify exact CP BOOT RAM struct + native 640x480 AP OSD struct */
    const u16 exp_w[6] = { 0, 14, 79, 90, 28, 10 };
    const u16 exp_h[6] = { 0, 16, 64, 28, 90, 10 };
    for (u32 m = 1u; m < AFSPOT_NCHOICES; m++) {
        CHK(af_apply_tx(&d, m, &ops, &cp) == AF_ERR_OK, "apply custom preset ok");
        CHK(cp.last_addr == CP_AF_BOX_REG_ADDR, "wrote exact W23_AF_BOX_REG @ 0x00115840");
        struct cp_af_box_reg *r = (struct cp_af_box_reg *)cp.reg64;
        CHK(r->magic == AFBX_MAGIC && r->box_w == exp_w[m] && r->box_h == exp_h[m] && r->mode_mask == 7u,
            "CP BOOT RAM reg matches preset");
        CHK(d.osd_active == 1u && d.osd_half_w == exp_w[m] && d.osd_half_h == exp_h[m],
            "AP OSD reticle reg matches exact Sony 640x480 scale");
    }

    /* 3. Restore Stock (Off / Put-Back) */
    CHK(af_apply_tx(&d, 0u, &ops, &cp) == AF_ERR_OK, "restore stock ok");
    struct cp_af_box_reg *r0 = (struct cp_af_box_reg *)cp.reg64;
    CHK(r0->magic == 0u && r0->box_w == 0u && r0->box_h == 0u, "CP BOOT RAM reg zeroed on Off");
    CHK(d.osd_active == 0u && d.cur_mode == 0u, "AP OSD cleared on Off");

    /* 4. DMA failure path & UXMB toast (3200 ms, all strings < 48 B) */
    cp.fail_next = 1;
    CHK(af_apply_tx(&d, 2u, &ops, &cp) == AF_ERR_DMA_WR && d.osd_active == 0u, "DMA error fails closed without mutating OSD");

    memset(&g_bus, 0, sizeof g_bus);
    CHK(ux_post_toast(0x100000ULL, UX_SRC_AFSPOT, UX_PRIO_ACTION, af_toast_accent(1u),
                      af_toast_dur_ms(1u, AF_FA_RES_SWITCHED), UX_TF_REPLACE_SRC,
                      af_toast_text_ex(1u, AF_FA_RES_SWITCHED)) == 1,
        "UXMB toast XS 3200ms");
    CHK(strstr(g_bus.slots[0].text, "XS (14x16)") != NULL && g_bus.slots[0].accent == UX_ACCENT_CYAN &&
        g_bus.slots[0].dur_ms == 3200u, "toast text/accent/3200ms");
    for (u32 m = 0u; m < AFSPOT_NCHOICES; m++) {
        for (u32 r = 0u; r <= AF_FA_RES_IPC_FAIL; r++) {
            CHK(strlen(af_toast_text_ex(m, r)) < sizeof(g_bus.slots[0].text), "toast string fits UX_TOAST_MAX_TEXT");
        }
    }

    /* 5. Pure-RAM Focus Area vertical integration tests */
    test_focus_area_vertical_integration();

    /* 6. Wave 52C LiveView Custom AF Spot Bracket Overlay renderer tests */
    {
        static u16 bmp16[640u * 480u];
        static u32 bmp32[1024u * 768u];
        /* Gating: Stills/Movie + Spot + LiveView SID only; 0 px in Playback/Menu/Wide */
        CHK(af_should_draw_bracket(1u, 3u, 0u, AF_FA_SPOT) == 1u, "draw enabled in Movie Spot LiveView");
        CHK(af_should_draw_bracket(3u, 2u, 0u, AF_FA_SPOT) == 1u, "draw enabled in Stills Spot LiveView");
        CHK(af_should_draw_bracket(0u, 3u, 0u, AF_FA_SPOT) == 0u, "draw off when mode==0");
        CHK(af_should_draw_bracket(2u, 4u, 0u, AF_FA_SPOT) == 0u, "draw off in Playback");
        CHK(af_should_draw_bracket(2u, 3u, 0x2e1u, AF_FA_SPOT) == 0u, "draw off in Menu");
        CHK(af_should_draw_bracket(2u, 3u, 0u, AF_FA_WIDE) == 0u, "draw off when Focus Area != Spot");

        /* Distinct bounding dimensions across ALL 5 custom presets on 640x480 LCD! */
        u32 px_cnt[6] = { 0 };
        for (u32 m = 1u; m < AFSPOT_NCHOICES; m++) {
            memset(bmp16, 0, sizeof(bmp16));
            af_draw_bracket_offbitmap(bmp16, 640u, 480u, 640u, 1u, m, 320u, 240u, (m == 3u) ? 1u : 0u);
            /* Safe zone: 0 px touched in top bar y < 42 or bottom bar y >= 432 */
            int safe = 1;
            for (u32 y = 0u; y < 42u; y++) for (u32 x = 0u; x < 640u; x++) if (bmp16[y * 640u + x] != 0u) safe = 0;
            for (u32 y = 432u; y < 480u; y++) for (u32 x = 0u; x < 640u; x++) if (bmp16[y * 640u + x] != 0u) safe = 0;
            CHK(safe == 1, "AF bracket respects strict [42..431] HUD safe zone");
            for (u32 k = 0u; k < 640u * 480u; k++) if (bmp16[k] != 0u) px_cnt[m]++;
            CHK(px_cnt[m] > 80u, "AF bracket draws visible frame & corner brackets");
        }
        /* Wide Bar (3:1, 180x56) draws green when AF locked & reaches x = 320 +/- 90 */
        memset(bmp16, 0, sizeof(bmp16));
        af_draw_bracket_offbitmap(bmp16, 640u, 480u, 640u, 1u, 3u, 320u, 240u, 1u);
        CHK(bmp16[240u * 640u + 230u] == 0x0E4Fu && bmp16[240u * 640u + 410u] == 0x0E4Fu,
            "Wide Bar 3:1 renders exact 180px width in Sony AF Green when locked");
        /* EVF 1024x768 ABGR8888 (fmt==2) path */
        memset(bmp32, 0, sizeof(bmp32));
        af_draw_bracket_offbitmap(bmp32, 1024u, 768u, 1024u, 2u, 2u, 320u, 240u, 0u);
        u32 evf_px = 0u;
        for (u32 k = 0u; k < 1024u * 768u; k++) if (bmp32[k] != 0u) evf_px++;
        CHK(evf_px > 500u, "EVF 1024x768 ABGR8888 bracket renders cleanly");

        /* Wave 53: Live interactive C2+D-pad WxH resize FSM, clamping, Gold render, toast & CP reg */
        struct data rd;
        memset(&rd, 0, sizeof rd);
        rd.cur_mode = 2u; rd.osd_active = 1u; rd.osd_half_w = 79u; rd.osd_half_h = 64u;
        /* Holding C2 alone highlights Gold without marking resize_dirty */
        CHK(af_resize_step_keys(&rd, 1u, 0u) == AF_RSZ_CHANGED && rd.resize_dirty == 0u,
            "C2 hold enters Gold highlight cleanly without dirtying");
        /* Right + Up steps by +6 each */
        CHK(af_resize_step_keys(&rd, 1u, AF_DIR_RIGHT) == AF_RSZ_CHANGED && rd.osd_half_w == 85u && rd.custom_resized == 1u,
            "C2+Right widens box by +6 to 85");
        /* Holding same Right key does not auto-repeat without release */
        CHK(af_resize_step_keys(&rd, 1u, AF_DIR_RIGHT) == AF_RSZ_NONE && rd.osd_half_w == 85u,
            "C2+Right edge-triggered (no runaway repeat)");
        /* Release Right, press Down */
        CHK(af_resize_step_keys(&rd, 1u, 0u) == AF_RSZ_NONE, "C2 held arrow release is quiet");
        CHK(af_resize_step_keys(&rd, 1u, AF_DIR_DOWN) == AF_RSZ_CHANGED && rd.osd_half_h == 58u,
            "C2+Down shrinks height by -6 to 58");
        /* Release C2 triggers commit! */
        CHK(af_resize_step_keys(&rd, 0u, 0u) == AF_RSZ_COMMIT && rd.resize_dirty == 0u,
            "C2 release with dirty resize emits AF_RSZ_COMMIT");
        /* Clamping at min (10x10) and max (120x110) */
        rd.osd_half_w = 12u; rd.osd_half_h = 12u;
        (void)af_resize_step_keys(&rd, 1u, AF_DIR_LEFT | AF_DIR_DOWN);
        CHK(rd.osd_half_w == 10u && rd.osd_half_h == 10u, "C2 resize clamps strictly at 10x10 min");
        (void)af_resize_step_keys(&rd, 1u, 0u);
        rd.osd_half_w = 118u; rd.osd_half_h = 108u;
        (void)af_resize_step_keys(&rd, 1u, AF_DIR_RIGHT | AF_DIR_UP);
        CHK(rd.osd_half_w == 120u && rd.osd_half_h == 110u, "C2 resize clamps strictly at 120x110 max");
        /* Custom CP reg builder + af_apply_tx_wh */
        struct sim_af_cp cp2;
        memset(&cp2, 0, sizeof cp2);
        CHK(af_apply_tx_wh(&rd, 2u, 72u, 42u, &ops, &cp2) == AF_ERR_OK, "af_apply_tx_wh writes custom 72x42 to CP");
        struct cp_af_box_reg *rc = (struct cp_af_box_reg *)cp2.reg64;
        CHK(rc->magic == AFBX_MAGIC && rc->box_w == 72u && rc->box_h == 42u && rc->sat_w == 36u && rc->sat_h == 21u,
            "CP BOOT RAM reg holds exact custom 72x42 + half sat 36x21");
        /* Toast & WxH tag formatting */
        char wh_tag[10]; char msg[44];
        af_fmt_wh_tag(wh_tag, 72u, 42u);
        af_fmt_custom_toast(msg, 72u, 42u);
        CHK(strcmp(wh_tag, "72X42") == 0 && strstr(msg, "CUSTOM 72x42") != NULL,
            "live WxH tag (72X42) & custom toast (CUSTOM 72x42) formatted cleanly");
        /* Gold Cinema highlight while resizing on 640x480 LCD */
        memset(bmp16, 0, sizeof(bmp16));
        af_draw_bracket_offbitmap_ex(bmp16, 640u, 480u, 640u, 1u, 2u, 320u, 240u, 0u, 72u, 42u, 1u, 1u);
        CHK(bmp16[240u * 640u + (320u - 72u)] == 0xFA2Fu && bmp16[240u * 640u + (320u + 72u)] == 0xFA2Fu,
            "live resize renders exact 72px half-width bracket in Cinema Gold 0xFA2F");
    }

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
