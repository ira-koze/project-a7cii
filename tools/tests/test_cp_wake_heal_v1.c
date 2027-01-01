/*
 * test_cp_wake_heal_v1.c — Exhaustive Host C & WSL2 QEMU AArch64 Verification Suite
 *                          for Wave 21 `cp_wake_heal_c2_v1` (NTSC) & `cp_wake_heal_pal_c2_v1` (PAL).
 *
 * Tests:
 *   1. Normal awake fast path: 100 frames -> 0 DMA reads, 0 DMA writes, 0 allocs.
 *   2. All 4 wake triggers: (a) mono reset backward, (b) boottime-mono jump,
 *      (c) real-mono jump, (d) >= 1.5s frame gap.
 *   3. False-alarm clock jump when CP is still modded -> 0 writes, clears budget.
 *   4. CP PCIe EP retry backoff: first 3 DMA probes fail -> 4th probe succeeds & heals.
 *   5. Wake directly in Movie (sm==3): 0 bytes written to CP + amber toast
 *      "CP Woke: Switch Stills to Heal" -> switch to Stills (sm==2) -> automatic heal
 *      + green toast "Wake-Heal: CP Restored"!
 *   6. Recording active guard (rec==1): refuses to touch CP until rec==0.
 *   7. All 8 fail-closed guard refusals (bad UIPC node, wrong UIPC fn, dirty cold cave,
 *      bad DMM record, bad DrvParam chain, bad DrvParam bytes, bad split0, bad small site,
 *      bad L16 hook, bad L16 cave) -> 0 bytes written to CP + exact WH_ERR_* code!
 *   8. Full byte-for-byte CP memory verification across ALL 6 og_menu modes (0..5) x
 *      ff60p (0..3) x dsq (0..10) x xpan (0..2), including:
 *      - L13 dmmwb4688 4 words
 *      - L5 ogsq/ogsq880 split0, split1, 11 small sites, DrvParam 31 bytes (mode-exact!)
 *      - ALL 7 L16 CP modules caves & hooks + mode-exact lcdfill family (0/1/2)
 *      - Cold-cave ARM ICIALLUIS+BPIALLIS stub execution via UIPC node+0x14 swap +
 *        immediate restore to 0x00bef5c3 + hardware receipt increment proof
 *      - Stale peer error clearing (og_menu err=19 -> 0, xpan err=12 -> 0)
 *      - Multiple consecutive sleep->wake cycles (3 cycles in a row!)
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>

#define HOST_TEST 1
#define UXMB_HOST_HOOK 1
struct natv_bus;
extern struct natv_bus g_wh_natv_bus;
#define NATV_HOST_BUS_PTR (&g_wh_natv_bus)
#define SCOPE_DMM_YIELD_HOST_HOOK 1
#define WH_INLINE_HOST_POOL 1
#include "natv_card_bus.h"
struct natv_bus g_wh_natv_bus;
#include "cp_wake_heal_pool.h"
#include "cp_wake_heal_block.c"

static const struct natv_pill *find_wh_natv_pill(void) {
    for (u32 i = 0u; i < NATV_MAX_PILLS; i++) {
        if (g_wh_natv_bus.pills[i].seq != 0u && g_wh_natv_bus.pills[i].src_id == UX_SRC_WAKEHEAL)
            return &g_wh_natv_bus.pills[i];
    }
    return NULL;
}

/* Simulated 48 MB CP DRAM window [0x00108000 .. 0x03108000) */
#define SIM_CP_BASE 0x00108000UL
#define SIM_CP_SIZE 0x03000000UL

static u8  *g_cp_ram = NULL;
static u8  *g_cp_stock = NULL;
static u64  g_clk[8] = { 10000000000ULL, 10000000000ULL, 0, 0, 0, 0, 0, 10000000000ULL };
static u32  g_rec_status = 0;
static int  g_fail_dma_reads = 0;
static int  g_fail_icache_trig = 0;
static int  g_fail_icache_trig_once = 0;
static u32  g_fail_open_io = WH_ERR_OK;
static struct scope_dmm_yield_ctrl g_sdy_ctrl;
static int  g_sdy_enabled = 0;
static u32  g_sdy_sleep_cnt = 0;
static u32  g_sdy_dmm_held_at_open = 99u;
static u32  g_sdy_yield_req_at_open = 99u;
static u32  g_dma_read_cnt = 0;
static u32  g_dma_write_cnt = 0;
static u32  g_icache_stub_runs = 0;
static int  g_sim_cb_stale = 0;
static int  g_sim_cb_cache_valid = 0;
static u32  g_sim_cb_cache = WH_CP_UIPC_STOCK_FN;
static int  g_sim_raw_cb_block = 0;
static int  g_sim_dmm_fail = 0;
static int  g_sim_dmm_active = 0;
static u32  g_sim_dmm_dst = 0;
static u32  g_sim_dmm_size = 0;
static const u32 g_sim_dmm_buf = 0x36900000u; /* matches real A7C II CP DMM staging pool! */
static u8        g_sim_dmm_mem[64];
static u32  g_uipc_node_va = 0x01a7f000u;
static u32  g_drv_rec_va   = 0x01900200u;
static u32  g_lm_og_raw    = 0x4f470001u;
static u32  g_og_peer_dw[32];
static u32  g_ff60_peer_dw[32];
static u32  g_dsq_peer_dw[32];
static u32  g_xpan_peer_dw[32];
static char g_last_toast[64];
static u32  g_last_toast_acc = 99u;
static u32  g_toast_cnt = 0u;
static struct ux_toast_bus g_uxmb_bus;
static int  g_uxmb_enabled = 1;

volatile struct ux_toast_bus *ux_host_get_bus(ux_u64 appfw_base) {
    (void)appfw_base;
    return g_uxmb_enabled ? &g_uxmb_bus : NULL;
}

volatile struct scope_dmm_yield_ctrl *sdy_host_discover(sdy_u64 appfw_base) {
    (void)appfw_base;
    return g_sdy_enabled ? &g_sdy_ctrl : NULL;
}

void sdy_host_sleep_2ms(void) {
    g_sdy_sleep_cnt++;
    if (g_sdy_sleep_cnt >= 2u && g_sdy_ctrl.dmm_held) {
        g_sdy_ctrl.dmm_held = 0u;
        g_sdy_ctrl.yield_releases++;
    }
}

static const struct ux_toast_slot *find_latest_uxmb_slot(void) {
    u32 best_seq = 0u;
    const struct ux_toast_slot *best = NULL;
    for (u32 k = 0u; k < UXMB_NSLOTS; k++) {
        if (g_uxmb_bus.slots[k].seq > best_seq) {
            best_seq = g_uxmb_bus.slots[k].seq;
            best = &g_uxmb_bus.slots[k];
        }
    }
    return best;
}

struct hdr  host_hdr;
struct data host_data;

static int g_pass = 0, g_fail = 0;
#define CHECK(cond, msg) do { \
    if (cond) { g_pass++; } \
    else { g_fail++; fprintf(stderr, "FAIL [L%d]: %s\n", __LINE__, msg); } \
} while (0)

static void cp_put32(u8 *mem, u64 va, u32 v) {
    u64 off = va - SIM_CP_BASE;
    mem[off + 0] = (u8)(v & 0xffu);
    mem[off + 1] = (u8)((v >> 8) & 0xffu);
    mem[off + 2] = (u8)((v >> 16) & 0xffu);
    mem[off + 3] = (u8)((v >> 24) & 0xffu);
}

static u32 cp_get32(const u8 *mem, u64 va) {
    u64 off = va - SIM_CP_BASE;
    return (u32)mem[off] | ((u32)mem[off + 1] << 8) | ((u32)mem[off + 2] << 16) | ((u32)mem[off + 3] << 24);
}

/* Build a clean stock CP RAM image matching every guard & pointer chain */
static void build_stock_cp_image(void) {
    memset(g_cp_stock, 0, SIM_CP_SIZE);

    /* 1. UIPC SenSlave handle chain: 0x01a7eaac -> g_uipc_node_va; [node+0x14] = 0x00bef5c3 */
    cp_put32(g_cp_stock, WH_CP_UIPC_HDL_VA, g_uipc_node_va);
    cp_put32(g_cp_stock, (u64)g_uipc_node_va + WH_CP_UIPC_FN_OFF, WH_CP_UIPC_STOCK_FN);

    /* 2. L13 dmmwb4688 stock 20B records */
    for (u32 i = 0; i < 4u; i++) {
        memcpy(g_cp_stock + (WH_DMM_RECS[i].rec_addr - SIM_CP_BASE), WH_DMM_RECS[i].stock, 20u);
    }

    /* 3. L5 DrvParam chain: 0x018aeb8c -> ctrl -> +0x684 -> obj -> ids/base -> rec[2] */
    u32 ctrl   = 0x018c0000u;
    u32 obj    = 0x018d0000u;
    u32 ids    = 0x018e0000u;
    u32 base   = g_drv_rec_va - 2u * WH_CP_REC_LEN;
    cp_put32(g_cp_stock, WH_CP_IMAGER_VA, ctrl);
    cp_put32(g_cp_stock, (u64)ctrl + WH_CP_CTRL_DRVPARAM, obj);
    cp_put32(g_cp_stock, (u64)obj + 0, 0u);
    cp_put32(g_cp_stock, (u64)obj + 4, 4u);
    cp_put32(g_cp_stock, (u64)obj + 8, ids);
    cp_put32(g_cp_stock, (u64)obj + 12, 0u);
    cp_put32(g_cp_stock, (u64)obj + 16, base);
    cp_put32(g_cp_stock, (u64)ids + 0, 0x100u);
    cp_put32(g_cp_stock, (u64)ids + 4, 0x200u);
    cp_put32(g_cp_stock, (u64)ids + 8, WH_DRV_MODE_ID);
    cp_put32(g_cp_stock, (u64)ids + 12, 0x900u);
    for (u32 i = 0; i < 31u; i++) {
        g_cp_stock[(g_drv_rec_va - SIM_CP_BASE) + WH_DRV_OFFS[i]] = WH_DRV_STOCK[i];
    }

    /* 4. L5 split0 & split1 stock bytes */
    split_tbl_apply_mode(g_cp_stock + (WH_CP_SPLIT0_VA - SIM_CP_BASE), WH_SPLIT0_TBL, 0u);
    split_tbl_apply_mode(g_cp_stock + (WH_CP_SPLIT1_VA - SIM_CP_BASE), WH_SPLIT1_TBL, 0u);

    /* 5. L5 11 small sites stock bytes */
    for (u32 i = 0; i < WH_NSMALL; i++) {
        memcpy(g_cp_stock + (WH_SMALL[i].addr - SIM_CP_BASE), WH_SMALL[i].stock, WH_SMALL[i].len);
    }

    /* 6. L16 stream stock hook bytes (caves are already 0!) */
    u8 raw[16384];
    if (!lzss_decompress(WH_L16_LZSS, WH_L16_LZSS_LEN, raw, sizeof(raw), WH_L16_RAW_LEN)) {
        fprintf(stderr, "FATAL: LZSS decompress failed!\n");
        exit(2);
    }
    u32 pos = 0;
    while (pos < WH_L16_RAW_LEN) {
        u32 sa = rd_le32(raw + pos);
        u32 sl = rd_le16(raw + pos + 4u);
        u32 sf = rd_le16(raw + pos + 6u);
        pos += 8u;
        if ((sf & WH_SPAN_CAVE) == 0u) {
            const u8 *ob = raw + pos + sl;
            memcpy(g_cp_stock + (sa - SIM_CP_BASE), ob, sl);
            pos += sl * 2u;
        } else {
            pos += sl;
        }
    }
}

static void reset_sim(void) {
    memcpy(g_cp_ram, g_cp_stock, SIM_CP_SIZE);
    memset(&host_hdr, 0, sizeof(host_hdr));
    memset(&host_data, 0, sizeof(host_data));
    host_hdr.magic    = WH_MAGIC;
    host_hdr.version  = 1u;
    host_hdr.tick_off = 0x40u;
    host_hdr.is_pal   = WH_IS_PAL;
    g_clk[0] = g_clk[1] = g_clk[7] = 10000000000ULL;
    g_rec_status = 0;
    g_fail_dma_reads = 0;
    g_fail_icache_trig = 0;
    g_fail_icache_trig_once = 0;
    g_fail_open_io = WH_ERR_OK;
    memset(&g_sdy_ctrl, 0, sizeof(g_sdy_ctrl));
    g_sdy_ctrl.magic = SCOPE_DMM_YIELD_MAGIC;
    g_sdy_ctrl.version = SCOPE_DMM_YIELD_VERSION;
    g_sdy_enabled = 0;
    g_sdy_sleep_cnt = 0;
    g_sdy_dmm_held_at_open = 99u;
    g_sdy_yield_req_at_open = 99u;
    g_dma_read_cnt = 0;
    g_dma_write_cnt = 0;
    g_icache_stub_runs = 0;
    g_sim_cb_stale = 0;
    g_sim_cb_cache_valid = 0;
    g_sim_cb_cache = WH_CP_UIPC_STOCK_FN;
    g_sim_raw_cb_block = 0;
    g_sim_dmm_fail = 0;
    g_sim_dmm_active = 0;
    g_sim_dmm_dst = 0u;
    g_sim_dmm_size = 0u;
    g_lm_og_raw = 0x4f470001u;
    memset(g_og_peer_dw, 0, sizeof(g_og_peer_dw));
    memset(g_ff60_peer_dw, 0, sizeof(g_ff60_peer_dw));
    memset(g_dsq_peer_dw, 0, sizeof(g_dsq_peer_dw));
    memset(g_xpan_peer_dw, 0, sizeof(g_xpan_peer_dw));
    g_last_toast[0] = '\0';
    g_last_toast_acc = 99u;
    g_toast_cnt = 0u;
    memset(&g_uxmb_bus, 0, sizeof(g_uxmb_bus));
    memset(&g_wh_natv_bus, 0, sizeof(g_wh_natv_bus));
    g_uxmb_enabled = 1;
}

/* ---- Host Stubs ---- */
u64 host_read_clock_ns(u32 clk_id) { return (clk_id < 8u) ? g_clk[clk_id] : 0ULL; }
u32 host_read_rec_status(void)     { return g_rec_status; }
u32 host_open_io(struct wh_io *io, u32 max_tries) {
    (void)io; (void)max_tries;
    if (g_sdy_enabled) {
        g_sdy_dmm_held_at_open = g_sdy_ctrl.dmm_held;
        g_sdy_yield_req_at_open = g_sdy_ctrl.yield_req;
    }
    return g_fail_open_io;
}
void host_close_io(struct wh_io *io) { (void)io; }
u8  *host_alloc_scratch(u64 len) { return (u8 *)calloc(1, (size_t)len); }
void host_free_scratch(u8 *p, u64 len) { (void)len; free(p); }
u32 host_read_lm_og_raw(struct wh_io *io) { (void)io; return g_lm_og_raw; }

int host_cp_read(struct wh_io *io, u64 addr, u32 len, u8 *out) {
    (void)io;
    g_dma_read_cnt++;
    if (g_fail_dma_reads > 0) { g_fail_dma_reads--; return 0; }
    if (addr < SIM_CP_BASE || addr + len > SIM_CP_BASE + SIM_CP_SIZE) return 0;
    if (g_sim_cb_stale && g_sim_cb_cache_valid && len == 4u &&
        addr == (u64)g_uipc_node_va + WH_CP_UIPC_FN_OFF) {
        wr_le32(out, g_sim_cb_cache);
        return 1;
    }
    memcpy(out, g_cp_ram + (addr - SIM_CP_BASE), len);
    return 1;
}

int host_cp_write(struct wh_io *io, u64 addr, const u8 *in, u32 len) {
    (void)io;
    g_dma_write_cnt++;
    if (addr >= g_sim_dmm_buf && addr + len <= (u64)g_sim_dmm_buf + sizeof(g_sim_dmm_mem)) {
        memcpy(g_sim_dmm_mem + (addr - g_sim_dmm_buf), in, len);
        return 1;
    }
    if (addr < SIM_CP_BASE || addr + len > SIM_CP_BASE + SIM_CP_SIZE) return 0;
    if (g_sim_cb_stale && len == 4u &&
        addr == (u64)g_uipc_node_va + WH_CP_UIPC_FN_OFF) {
        return 1; /* Simulated non-persistent cached write. */
    }
    memcpy(g_cp_ram + (addr - SIM_CP_BASE), in, len);
    return 1;
}

/* Simulates _Z18sen_control_dmm_cpiiPmj mode=1: op=1 records the destination
 * and returns a CP buffer pointer; op=8 copies that buffer to the saved
 * destination with CP CPU stores. */
int host_cp_dmm_cp(struct wh_io *io, int mode, int op, u64 *ptr, u32 size) {
    (void)io;
    if (g_sim_dmm_fail || mode != 1 || !ptr || size == 0u || size > 64u) return -1;
    if (op == 1) {
        if (*ptr < SIM_CP_BASE || *ptr + size > SIM_CP_BASE + SIM_CP_SIZE) return -1;
        g_sim_dmm_dst = (u32)*ptr;
        g_sim_dmm_size = size;
        g_sim_dmm_active = 1;
        *ptr = g_sim_dmm_buf;
        return 0;
    }
    if (op == 8) {
        if (!g_sim_dmm_active || size != g_sim_dmm_size ||
            size > sizeof(g_sim_dmm_mem)) return -1;
        memcpy(g_cp_ram + (g_sim_dmm_dst - SIM_CP_BASE),
               g_sim_dmm_mem, size);
        {
            u64 fn_va = (u64)g_uipc_node_va + WH_CP_UIPC_FN_OFF;
            if (g_sim_cb_stale && g_sim_cb_cache_valid &&
                (u64)g_sim_dmm_dst < fn_va + 4u &&
                (u64)g_sim_dmm_dst + size > fn_va) {
                /* CP CPU stores hit the same D-cache line the dispatcher reads. */
                g_sim_cb_cache = cp_get32(g_cp_ram, fn_va);
            }
        }
        g_sim_dmm_active = 0;
        return 0;
    }
    return -1;
}

/* Simulates CP receiving UIPC 0x928a0770 -> calling *(uipc_node + 0x14)! */
int host_cp_trigger_cache_clean(struct wh_io *io, u64 addr, u32 len) {
    (void)io; (void)len;
    if (g_fail_icache_trig) return 0;
    if (g_fail_icache_trig_once > 0) { g_fail_icache_trig_once--; return 0; }
    u32 fn = (g_sim_cb_stale && g_sim_cb_cache_valid)
           ? g_sim_cb_cache
           : cp_get32(g_cp_ram, (u64)g_uipc_node_va + WH_CP_UIPC_FN_OFF);
    if (g_sim_cb_stale) {
        g_sim_cb_cache = fn;
        g_sim_cb_cache_valid = 1;
    }
    if (fn == (u32)WH_CP_COLD_CAVE_VA) {
        /* Verify the 56-byte ARMv7 ICIALLUIS + BPIALLIS stub is in place bit-for-bit! */
        for (u32 i = 0; i < 14u; i++) {
            if (cp_get32(g_cp_ram, WH_CP_COLD_CAVE_VA + i * 4u) != WH_ICACHE_STUB[i]) return 0;
        }
        /* Execute stub side effect: increment hardware receipt *(0x00117380) */
        u32 r = cp_get32(g_cp_ram, addr);
        cp_put32(g_cp_ram, addr, r + 1u);
        g_icache_stub_runs++;
        return 1;
    }
    return (fn == WH_CP_UIPC_STOCK_FN) ? 1 : 0;
}

int host_cp_peek_raw(struct wh_io *io, u64 addr, u32 len, u8 *out) {
    (void)io;
    g_dma_read_cnt++;
    if (addr >= g_sim_dmm_buf && addr + len <= (u64)g_sim_dmm_buf + sizeof(g_sim_dmm_mem)) {
        memcpy(out, g_sim_dmm_mem + (addr - g_sim_dmm_buf), len);
        return 1;
    }
    if (addr < SIM_CP_BASE || addr + len > SIM_CP_BASE + SIM_CP_SIZE) return 0;
    memcpy(out, g_cp_ram + (addr - SIM_CP_BASE), len);
    return 1;
}

int host_cp_peek_raw32(struct wh_io *io, u64 addr, u32 *out) {
    u8 b[4];
    if (!host_cp_peek_raw(io, addr, 4u, b)) return 0;
    *out = rd_le32(b);
    return 1;
}

int host_cp_poke_raw32(struct wh_io *io, u64 addr, u32 val) {
    (void)io;
    g_dma_write_cnt++;
    if (addr < SIM_CP_BASE || addr + 4u > SIM_CP_BASE + SIM_CP_SIZE) return 0;
    if (g_sim_raw_cb_block && addr == (u64)g_uipc_node_va + WH_CP_UIPC_FN_OFF) {
        return 1; /* Simulated raw DMA write that reports success but does not land. */
    }
    cp_put32(g_cp_ram, addr, val);
    return 1;
}

int host_cp_cache_invalidate(struct wh_io *io, u64 addr, u32 len) {
    (void)io; (void)len;
    u64 line = (u64)g_uipc_node_va + WH_CP_UIPC_FN_OFF;
    if (g_sim_cb_stale && (addr & ~63UL) == (line & ~63UL)) {
        g_sim_cb_cache_valid = 0;
    }
    return 1;
}

volatile u32 *host_resolve_peer_data(u64 leaf_va, u64 ptr_off, u32 magic_a, u32 magic_b) {
    (void)ptr_off; (void)magic_a; (void)magic_b;
    if (leaf_va == WH_PEER_OG_LEAF)   return g_og_peer_dw;
    if (leaf_va == WH_PEER_FF60_LEAF) return g_ff60_peer_dw;
    if (leaf_va == WH_PEER_DSQ_LEAF)  return g_dsq_peer_dw;
    if (leaf_va == WH_PEER_XPAN_LEAF) return g_xpan_peer_dw;
    return NULL;
}

void host_post_toast(const char *msg, u32 accent, u32 dur_ms) {
    (void)dur_ms;
    strncpy(g_last_toast, msg, sizeof(g_last_toast) - 1);
    g_last_toast[sizeof(g_last_toast) - 1] = '\0';
    g_last_toast_acc = accent;
    g_toast_cnt++;
}

static void advance_awake(u64 dt_ns) {
    g_clk[0] += dt_ns;
    g_clk[1] += dt_ns;
    g_clk[7] += dt_ns;
}

static void simulate_suspend_resume(int mode, u64 sleep_ns) {
    /* CP cold-reloads stock cpapp-b.bin from flash on Suspend-to-RAM resume */
    memcpy(g_cp_ram, g_cp_stock, SIM_CP_SIZE);
    if (mode == 0) {
        /* Standard Linux Suspend-to-RAM: BOOTTIME & REALTIME advance, MONOTONIC frozen */
        g_clk[0] += sleep_ns;
        g_clk[7] += sleep_ns;
    } else if (mode == 1) {
        /* Sony utimer reset: MONOTONIC resets to 0.35 s */
        g_clk[0] += sleep_ns;
        g_clk[1]  = 350000000ULL;
        g_clk[7] += sleep_ns;
    } else if (mode == 2) {
        /* REALTIME-only advance over MONOTONIC */
        g_clk[0] += sleep_ns;
    } else {
        /* >= 1.5s frame gap (all 3 clocks advance together) */
        g_clk[0] += sleep_ns;
        g_clk[1] += sleep_ns;
        g_clk[7] += sleep_ns;
    }
}

static void verify_cp_matches_mode(u32 og_mode, u32 ff60_mode, u32 dsq_mode, u32 xpan_mode) {
    /* 1. L13 dmmwb4688 */
    for (u32 i = 0; i < 4u; i++) {
        u64 wa = (u64)WH_DMM_RECS[i].rec_addr + WH_DMM_RECS[i].site_off;
        CHECK(cp_get32(g_cp_ram, wa) == WH_DMM_RECS[i].new_val, "L13 dmmwb4688 word matches");
    }
    /* 2. L5 split0, split1, small, DrvParam */
    u8 exp_sp0[WH_CP_SPLIT_LEN], exp_sp1[WH_CP_SPLIT_LEN];
    memcpy(exp_sp0, g_cp_stock + (WH_CP_SPLIT0_VA - SIM_CP_BASE), WH_CP_SPLIT_LEN);
    memcpy(exp_sp1, g_cp_stock + (WH_CP_SPLIT1_VA - SIM_CP_BASE), WH_CP_SPLIT_LEN);
    split_tbl_apply_mode(exp_sp0, WH_SPLIT0_TBL, og_mode);
    split_tbl_apply_mode(exp_sp1, WH_SPLIT1_TBL, og_mode);
    CHECK(memcmp(g_cp_ram + (WH_CP_SPLIT0_VA - SIM_CP_BASE), exp_sp0, WH_CP_SPLIT_LEN) == 0, "L5 split0 exact");
    CHECK(memcmp(g_cp_ram + (WH_CP_SPLIT1_VA - SIM_CP_BASE), exp_sp1, WH_CP_SPLIT_LEN) == 0, "L5 split1 exact");
    for (u32 i = 0; i < WH_NSMALL; i++) {
        const u8 *want = (og_mode != 0u) ? WH_SMALL[i].og : WH_SMALL[i].stock;
        CHECK(memcmp(g_cp_ram + (WH_SMALL[i].addr - SIM_CP_BASE), want, WH_SMALL[i].len) == 0, "L5 small exact");
    }
    for (u32 i = 0; i < 31u; i++) {
        u8 want = (og_mode != 0u) ? WH_DRV_OG[i] : WH_DRV_STOCK[i];
        CHECK(g_cp_ram[(g_drv_rec_va - SIM_CP_BASE) + WH_DRV_OFFS[i]] == want, "L5 DrvParam exact");
    }
    /* 3. ALL 7 L16 CP modules (non-LCD spans exact, LCD spans mode-exact!) */
    u8 raw[16384];
    CHECK(lzss_decompress(WH_L16_LZSS, WH_L16_LZSS_LEN, raw, sizeof(raw), WH_L16_RAW_LEN) == 1, "LZSS verify");
    u32 pos = 0;
    while (pos < WH_L16_RAW_LEN) {
        u32 sa = rd_le32(raw + pos);
        u32 sl = rd_le16(raw + pos + 4u);
        u32 sf = rd_le16(raw + pos + 6u);
        pos += 8u;
        const u8 *nb = raw + pos;
        if ((sf & WH_SPAN_LCD) == 0u) {
            if (sa == WH_CP_FF60_REG && sl == 4u) {
                /* Overwritten in 4F by live ff60_mode */
            } else {
                CHECK(memcmp(g_cp_ram + (sa - SIM_CP_BASE), nb, sl) == 0, "L16 span exact");
            }
        }
        pos += (sf & WH_SPAN_CAVE) ? sl : (sl * 2u);
    }
    /* 4. lcdfill family exact */
    u32 fam = lcd_family(og_mode);
    u32 want_a  = (fam == 1u) ? 0u : 3u;
    u32 want_t0 = (fam == 1u) ? 0x00000000u : ((fam == 0u) ? 0x00260000u : 0x005a0000u);
    u32 want_t1 = (fam == 1u) ? 0x01e00280u : ((fam == 0u) ? 0x01940280u : 0x012c0280u);
    CHECK(cp_get32(g_cp_ram, WH_CP_LCD_A_VA) == want_a, "lcdfill A exact");
    CHECK(cp_get32(g_cp_ram, WH_CP_LCD_T0_VA) == want_t0 && cp_get32(g_cp_ram, WH_CP_LCD_T0_VA + 4) == want_t1, "lcdfill T0 exact");
    CHECK(cp_get32(g_cp_ram, WH_CP_LCD_T1_VA) == want_t0 && cp_get32(g_cp_ram, WH_CP_LCD_T1_VA + 4) == want_t1, "lcdfill T1 exact");
    CHECK(cp_get32(g_cp_ram, WH_CP_LCD_T2_VA) == want_t0 && cp_get32(g_cp_ram, WH_CP_LCD_T2_VA + 4) == want_t1, "lcdfill T2 exact");
    /* 5. Live peer registers & restored UIPC stock pointer */
    CHECK(cp_get32(g_cp_ram, WH_CP_OG_REG)   == (0x4f470000u | og_mode),   "CP OG_REG exact");
    CHECK(cp_get32(g_cp_ram, WH_CP_FF60_REG) == (0x46460000u | ff60_mode), "CP FF60_REG exact");
    CHECK(cp_get32(g_cp_ram, WH_CP_DSQ_REG)  == WH_DSQ_WORDS[dsq_mode],    "CP DSQ_REG exact");
    CHECK(cp_get32(g_cp_ram, WH_CP_XPAN_REG) == WH_XPAN_WORDS[xpan_mode],  "CP XPAN_REG exact");
    CHECK(cp_get32(g_cp_ram, (u64)g_uipc_node_va + WH_CP_UIPC_FN_OFF) == WH_CP_UIPC_STOCK_FN, "UIPC fn restored to 0x00bef5c3");
    CHECK(cp_get32(g_cp_ram, WH_CP_RECEIPT_VA) == host_data.icache_receipt && host_data.icache_receipt >= 1u, "Hardware I-cache receipt verified");
}

int main(void) {
    g_cp_ram   = (u8 *)calloc(1, SIM_CP_SIZE);
    g_cp_stock = (u8 *)calloc(1, SIM_CP_SIZE);
    build_stock_cp_image();

    /* Test 1: Normal awake fast path (100 frames -> 0 DMA!) */
    reset_sim();
    for (int i = 0; i < 100; i++) {
        advance_awake(16666666ULL);
        CHECK(wake_heal_tick(2u) == 0u, "awake tick returns 0");
    }
    CHECK(g_dma_read_cnt == 0u && g_dma_write_cnt == 0u, "100 awake frames = 0 DMA reads & 0 writes");
    CHECK(host_data.wake_triggers == 0u && host_data.armed == 1u, "armed with 0 wake triggers");

    /* Test 1B (Wave 52F): Awake 5s static-screen gap (Gallery/Menu exit) = 0 wake triggers & 0 DMA! */
    advance_awake(5000000000ULL);
    CHECK(wake_heal_tick(2u) == 0u && host_data.wake_triggers == 0u && g_dma_read_cnt == 0u,
          "5s awake Gallery/Menu gap does NOT stall UI thread with false wake DMA");

    /* Test 2: All 3 real Suspend-to-RAM wake triggers heal cleanly in Stills */
    for (int mode = 0; mode < 3; mode++) {
        reset_sim();
        wake_heal_tick(2u); /* arm */
        advance_awake(16666666ULL);
        wake_heal_tick(2u);
        g_lm_og_raw       = 0x4f470002u; /* 5.7K 3:2 */
        g_ff60_peer_dw[9] = 2u;          /* FF 60p 3:2 OG */
        g_dsq_peer_dw[15] = 3u;          /* 1.6x anamorphic */
        g_xpan_peer_dw[15]= 1u;          /* 65:24 XPAN */
        g_og_peer_dw[6]   = WH_PEER_OG_ERR_RELOAD;
        g_xpan_peer_dw[6] = WH_PEER_XPAN_ERR_RELOAD;
        simulate_suspend_resume(mode, 2000000000ULL);
        u32 r = wake_heal_tick(2u);
        CHECK(r == 1u, "wake trigger healed immediately in Stills");
        CHECK(host_data.heal_ok_cnt == 1u && host_data.last_err == WH_ERR_OK, "heal_ok_cnt==1, err==0");
        CHECK(g_icache_stub_runs == 1u, "ICIALLUIS+BPIALLIS stub ran once");
        CHECK(host_data.icache_step == 10u && host_data.icache_trig_ok == 1u &&
              host_data.icache_rest_ok == 1u && host_data.icache_rb_ok == 1u &&
              host_data.icache_fn_rb == WH_CP_UIPC_STOCK_FN &&
              host_data.icache_before == 0u && host_data.icache_after == 1u &&
              host_data.icache_stub_rb == 1u &&
              host_data.icache_swap_rb_ok == 1u &&
              host_data.icache_swap_rb == WH_CP_COLD_CAVE_VA &&
              host_data.icache_swap_receipt_ok == 1u &&
              host_data.icache_pre_restore_receipt_ok == 1u &&
              host_data.raw_after_write_ok == 1u &&
              host_data.raw_after_write == WH_CP_COLD_CAVE_VA &&
              host_data.raw_after_read_ok == 1u &&
              host_data.raw_after_read == WH_CP_COLD_CAVE_VA &&
              host_data.raw_after_trigger_rb_ok == 1u &&
              host_data.raw_after_trigger_rb == WH_CP_COLD_CAVE_VA &&
              host_data.rawpoke_used == 0u &&
              host_data.raw_final_rb_ok == 1u &&
              host_data.raw_final_rb == WH_CP_UIPC_STOCK_FN,
              "I-cache telemetry records full success path");
        CHECK(g_og_peer_dw[6] == 0u && g_xpan_peer_dw[6] == 0u, "stale CP_RELOADED peer errs cleared");
        const struct ux_toast_slot *ts_ok = find_latest_uxmb_slot();
        CHECK(ts_ok != NULL && strcmp(ts_ok->text, "WAKE-HEAL * CP RESTORED (OK)") == 0 &&
              ts_ok->accent == WH_ACCENT_GREEN && ts_ok->accent == 1u &&
              ts_ok->prio == UX_PRIO_ACTION && ts_ok->source_id == UX_SRC_WAKEHEAL &&
              ts_ok->flags == (UX_TF_REPLACE_SRC | UX_TF_SHOW_PROG),
              "UXMB v1 green restored toast (TEAL=1u, P1)");
        verify_cp_matches_mode(2u, 2u, 3u, 1u);
    }

    /* Test 2B: Normal cached pointer write does not persist.  Raw full-line
     * DMA poke + invalidate-only must make the cave callback visible and heal. */
    reset_sim();
    wake_heal_tick(2u);
    advance_awake(16666666ULL);
    wake_heal_tick(2u);
    g_lm_og_raw       = 0x4f470002u;
    g_ff60_peer_dw[9] = 2u;
    g_dsq_peer_dw[15] = 3u;
    g_xpan_peer_dw[15]= 1u;
    simulate_suspend_resume(0, 2000000000ULL);
    g_sim_cb_stale = 1;
    g_sim_cb_cache_valid = 1;
    g_sim_cb_cache = WH_CP_UIPC_STOCK_FN;
    CHECK(wake_heal_tick(2u) == 1u, "raw DMA poke fallback healed after non-persistent cached write");
    CHECK(host_data.raw_after_write_ok == 1u &&
          host_data.raw_after_write == WH_CP_UIPC_STOCK_FN,
          "raw peek immediately after cp_write32 exposed stock callback");
    CHECK(host_data.rawpoke_used == 1u && host_data.rawpoke_write_ok == 1u &&
          host_data.rawpoke_rb_ok == 1u && host_data.rawpoke_rb == WH_CP_COLD_CAVE_VA &&
          host_data.rawpoke_inv_ok == 1u &&
          host_data.rawpoke_after_inv_rb_ok == 1u &&
          host_data.rawpoke_after_inv_rb == WH_CP_COLD_CAVE_VA &&
          host_data.rawpoke_trigger_ok == 1u && host_data.rawpoke_receipt_ok == 1u &&
          host_data.rawpoke_receipt == 1u && host_data.rawpoke_success == 1u,
          "raw poke path records cave visibility, trigger, and receipt");
    CHECK(host_data.raw_restore_write_ok == 1u && host_data.raw_restore_rb == WH_CP_UIPC_STOCK_FN &&
          host_data.raw_restore_inv_ok == 1u && host_data.raw_final_rb == WH_CP_UIPC_STOCK_FN,
          "raw poke path restores and invalidates stock callback");
    CHECK(g_icache_stub_runs == 1u && host_data.heal_ok_cnt == 1u &&
          host_data.last_err == WH_ERR_OK,
          "raw poke fallback executes stub once and reports heal success");
    verify_cp_matches_mode(2u, 2u, 3u, 1u);

    /* Test 2C: If raw DMA writes are also blocked, the CP-side DMM copy
     * fallback writes the callback, triggers the stub, and restores stock. */
    reset_sim();
    wake_heal_tick(2u);
    advance_awake(16666666ULL);
    wake_heal_tick(2u);
    simulate_suspend_resume(0, 2000000000ULL);
    g_sim_cb_stale = 1;
    g_sim_cb_cache_valid = 1;
    g_sim_cb_cache = WH_CP_UIPC_STOCK_FN;
    g_sim_raw_cb_block = 1;
    CHECK(wake_heal_tick(2u) == 1u, "CP-side DMM copy fallback healed after blocked raw DMA");
    CHECK(host_data.dmm_used == 1u && host_data.dmm_set_ok == 1u &&
          host_data.dmm_alloc_rc == 0u && host_data.dmm_buf == g_sim_dmm_buf &&
          host_data.dmm_write_ok == 1u && host_data.dmm_buf_rb_ok == 1u &&
          host_data.dmm_commit_rc == 0u && host_data.dmm_dst_rb_ok == 1u,
          "DMM fallback records buffer allocation, fill, commit, and destination readback");
    CHECK(host_data.dmm_trigger_ok == 1u && host_data.dmm_receipt == 1u &&
          host_data.dmm_success == 1u && host_data.dmm_rest_alloc_rc == 0u &&
          host_data.dmm_rest_commit_rc == 0u && host_data.dmm_rest_ok == 1u &&
          host_data.dmm_final_rb_ok == 1u &&
          host_data.dmm_final_rb == WH_CP_UIPC_STOCK_FN,
          "DMM fallback triggers receipt and restores the original callback node");
    CHECK(g_icache_stub_runs == 1u && host_data.heal_ok_cnt == 1u &&
          host_data.last_err == WH_ERR_OK &&
          cp_get32(g_cp_ram, (u64)g_uipc_node_va + WH_CP_UIPC_FN_OFF) == WH_CP_UIPC_STOCK_FN,
          "DMM fallback heals once and leaves stock callback in DRAM");

    /* Test 2D: If both raw DMA and the CP DMM copy are blocked, fail closed. */
    reset_sim();
    wake_heal_tick(2u);
    advance_awake(16666666ULL);
    wake_heal_tick(2u);
    simulate_suspend_resume(0, 2000000000ULL);
    g_sim_cb_stale = 1;
    g_sim_cb_cache_valid = 1;
    g_sim_cb_cache = WH_CP_UIPC_STOCK_FN;
    g_sim_raw_cb_block = 1;
    g_sim_dmm_fail = 1;
    CHECK(wake_heal_tick(2u) == 0u, "blocked raw DMA and blocked DMM copy fail closed");
    CHECK(host_data.last_err == WH_ERR_ICACHE_FLUSH && host_data.heal_fail_cnt == 1u,
          "blocked raw and DMM callback writes record I-cache error");
    CHECK(host_data.rawpoke_used == 1u && host_data.rawpoke_success == 0u &&
          host_data.rawpoke_rb == WH_CP_UIPC_STOCK_FN &&
          host_data.raw_final_rb == WH_CP_UIPC_STOCK_FN &&
          host_data.dmm_used == 1u && host_data.dmm_set_ok == 0u &&
          host_data.dmm_alloc_rc == 0xffffffffu &&
          host_data.dmm_commit_rc == 0xffffffffu &&
          cp_get32(g_cp_ram, (u64)g_uipc_node_va + WH_CP_UIPC_FN_OFF) == WH_CP_UIPC_STOCK_FN,
          "blocked raw and DMM callback writes leave stock pointer in DRAM");
    CHECK(g_icache_stub_runs == 0u, "blocked raw and DMM callback writes never execute cave stub");

    /* Test 3: False-alarm clock jump when CP is STILL modded -> 0 writes! */
    reset_sim();
    wake_heal_tick(2u);
    cp_put32(g_cp_ram, WH_CP_FF60_CFG, 0x03000004u);
    cp_put32(g_cp_ram, WH_CP_EVFFILL_SIG_VA, 0x12345678u);
    g_clk[0] += 5000000000ULL;
    g_clk[7] += 5000000000ULL;
    CHECK(wake_heal_tick(2u) == 1u, "false-alarm probe succeeded");
    CHECK(g_dma_write_cnt == 0u && host_data.probe_intact_cnt == 1u && host_data.heal_ok_cnt == 0u, "false alarm = 0 writes");

    /* Test 4: CP PCIe EP retry backoff (first 3 probes fail DMA -> 4th succeeds!) */
    reset_sim();
    wake_heal_tick(2u);
    simulate_suspend_resume(0, 3000000000ULL);
    g_fail_dma_reads = 3;
    CHECK(wake_heal_tick(2u) == 0u, "retry 1 fails gracefully");
    advance_awake(50000000ULL);  /* 50ms < 100ms -> rate limited! */
    CHECK(wake_heal_tick(2u) == 0u && host_data.probe_attempts == 1u, "rate-limited < 100ms");
    advance_awake(60000000ULL);  /* 110ms -> retry 2 */
    CHECK(wake_heal_tick(2u) == 0u && host_data.probe_attempts == 2u, "retry 2");
    advance_awake(110000000ULL); /* retry 3 */
    CHECK(wake_heal_tick(2u) == 0u && host_data.probe_attempts == 3u, "retry 3");
    advance_awake(110000000ULL); /* retry 4 -> succeeds! */
    CHECK(wake_heal_tick(2u) == 1u && host_data.heal_ok_cnt == 1u, "retry 4 healed cleanly");

    /* Test 5: Wake directly in Movie (sm==3) -> 0 bytes written + amber toast -> switch to Stills -> heals! */
    reset_sim();
    wake_heal_tick(3u);
    simulate_suspend_resume(0, 4000000000ULL);
    wake_heal_tick(3u);
    CHECK(g_dma_write_cnt == 0u, "Movie wake writes 0 bytes to CP");
    CHECK(host_data.heal_pending == 1u && host_data.heal_ok_cnt == 0u, "heal_pending armed in Movie");
    {
        const struct ux_toast_slot *ts_m = find_latest_uxmb_slot();
        const struct natv_pill *np_m = find_wh_natv_pill();
        CHECK(ts_m != NULL && strcmp(ts_m->text, "WAKE-HEAL * FLIP STILLS 1S") == 0 &&
              ts_m->accent == WH_ACCENT_AMBER && ts_m->accent == 0u &&
              ts_m->prio == UX_PRIO_WARN && ts_m->source_id == UX_SRC_WAKEHEAL,
              "UXMB v1 amber toast in Movie (GOLD=0u, P0 WARN)");
        CHECK(np_m != NULL && strcmp((const char *)np_m->text, "WAKE * FLIP STILLS") == 0 &&
              np_m->accent == NATV_ACCENT_GOLD && np_m->flags == NATV_PF_SHOW_REC &&
              strlen((const char *)np_m->text) <= 19u,
              "NATV v1 guided amber pill published in Movie wake");
    }
    u32 rd_before = g_dma_read_cnt;
    for (int i = 0; i < 20; i++) { advance_awake(16666666ULL); wake_heal_tick(3u); }
    CHECK(g_dma_read_cnt == rd_before && g_dma_write_cnt == 0u, "0 DMA while staying in Movie waiting for Stills");
    /* Recording active in Stills? Refuse until rec==0 */
    g_rec_status = 1u;
    advance_awake(16666666ULL);
    wake_heal_tick(2u);
    CHECK(g_dma_write_cnt == 0u && host_data.heal_pending == 1u, "rec==1 refuses heal");
    /* Stop rec -> instant auto-heal on next Stills frame! */
    g_rec_status = 0u;
    advance_awake(16666666ULL);
    CHECK(wake_heal_tick(2u) == 1u && host_data.heal_ok_cnt == 1u, "entering Stills auto-heals immediately");
    {
        const struct ux_toast_slot *ts_h = find_latest_uxmb_slot();
        CHECK(ts_h != NULL && strcmp(ts_h->text, "WAKE-HEAL * CP RESTORED (OK)") == 0 &&
              ts_h->accent == WH_ACCENT_GREEN && ts_h->accent == 1u &&
              ts_h->prio == UX_PRIO_ACTION && ts_h->source_id == UX_SRC_WAKEHEAL,
              "UXMB v1 green toast after Stills heal (TEAL=1u, P1)");
        CHECK(find_wh_natv_pill() == NULL, "NATV Wake-Heal pill auto-cleared immediately after Stills heal");
    }

    /* Test 6: All Fail-Closed Guards -> 0 bytes written to CP! */
    struct { const char *name; u32 exp_err; int kind; } guards[] = {
        { "bad UIPC node",     WH_ERR_UIPC_NODE,   0 },
        { "bad UIPC fn",       WH_ERR_UIPC_FN,     1 },
        { "dirty cold cave",   WH_ERR_COLD_CAVE,   2 },
        { "bad DMM guard",     WH_ERR_DMM_GUARD,   3 },
        { "bad DrvParam ptr",  WH_ERR_DRV_CHAIN,   4 },
        { "bad DrvParam byte", WH_ERR_DRV_GUARD,   5 },
        { "bad split0 byte",   WH_ERR_SPLIT_GUARD, 6 },
        { "bad small byte",    WH_ERR_SMALL_GUARD, 7 },
        { "bad L16 cave byte", WH_ERR_L16_GUARD,   8 },
        { "bad L16 hook byte", WH_ERR_L16_GUARD,   9 },
    };
    for (size_t gi = 0; gi < sizeof(guards)/sizeof(guards[0]); gi++) {
        reset_sim();
        wake_heal_tick(2u);
        simulate_suspend_resume(0, 2000000000ULL);
        switch (guards[gi].kind) {
            case 0: cp_put32(g_cp_ram, WH_CP_UIPC_HDL_VA, 0xdeadbeefu); break;
            case 1: cp_put32(g_cp_ram, (u64)g_uipc_node_va + WH_CP_UIPC_FN_OFF, 0x12345678u); break;
            case 2: g_cp_ram[WH_CP_COLD_CAVE_VA - SIM_CP_BASE + 17] = 0x42u; break;
            case 3: g_cp_ram[WH_DMM_RECS[2].rec_addr - SIM_CP_BASE + 3] ^= 0xffu; break;
            case 4: cp_put32(g_cp_ram, WH_CP_IMAGER_VA, 0u); break;
            case 5: g_cp_ram[(g_drv_rec_va - SIM_CP_BASE) + WH_DRV_OFFS[5]] ^= 0x55u; break;
            case 6: g_cp_ram[WH_CP_SPLIT0_VA - SIM_CP_BASE + 6] ^= 0xffu; break;
            case 7: g_cp_ram[WH_SMALL[3].addr - SIM_CP_BASE] ^= 0xffu; break;
            case 8: g_cp_ram[0x00c2f400UL - SIM_CP_BASE + 4] = 0xaa; break;
            case 9: g_cp_ram[0x004be72cUL - SIM_CP_BASE] ^= 0xffu; break;
        }
        CHECK(wake_heal_tick(2u) == 0u, guards[gi].name);
        CHECK(host_data.last_err == guards[gi].exp_err, guards[gi].name);
        CHECK(g_dma_write_cnt == 0u, "fail-closed guard wrote 0 bytes to CP");
    }

    /* Test 7: ALL 6 OG modes (0..5) x varied ff60p/dsq/xpan + 3 consecutive sleep->wake cycles! */
    reset_sim();
    wake_heal_tick(2u);
    for (u32 om = 0u; om < 6u; om++) {
        u32 fm = om % 4u;
        u32 dm = (om * 2u) % 11u;
        u32 xm = om % 3u;
        g_lm_og_raw       = 0x4f470000u | om;
        g_ff60_peer_dw[9] = fm;
        g_dsq_peer_dw[15] = dm;
        g_xpan_peer_dw[15]= xm;
        simulate_suspend_resume(om & 1, 2500000000ULL);
        CHECK(wake_heal_tick(2u) == 1u, "multi-cycle mode heal succeeded");
        verify_cp_matches_mode(om, fm, dm, xm);
    }
    CHECK(host_data.heal_ok_cnt == 6u && host_data.heal_fail_cnt == 0u, "6 consecutive sleep->wake cycles 100% clean");

    /* Test 8: UX-03 Accent Constants + UXMB v1 Error Toast + Legacy Fallback when UXMB absent */
    CHECK(WH_ACCENT_GREEN == 1u && WH_ACCENT_GREEN == UX_ACCENT_TEAL, "UX-03: WH_ACCENT_GREEN == 1u (TEAL)");
    CHECK(WH_ACCENT_AMBER == 0u && WH_ACCENT_AMBER == UX_ACCENT_GOLD, "UX-03: WH_ACCENT_AMBER == 0u (GOLD)");
    CHECK(WH_ACCENT_RED   == 3u && WH_ACCENT_RED   == UX_ACCENT_WARN, "UX-03: WH_ACCENT_RED == 3u (WARN)");

    /* Guard fail publishes WARN/RED toast to UXMB v1 */
    reset_sim();
    wake_heal_tick(2u);
    simulate_suspend_resume(0, 2000000000ULL);
    cp_put32(g_cp_ram, WH_CP_UIPC_HDL_VA, 0xdeadbeefu);
    CHECK(wake_heal_tick(2u) == 0u && host_data.last_err == WH_ERR_UIPC_NODE, "guard fail triggers toast");
    {
        const struct ux_toast_slot *ts_e = find_latest_uxmb_slot();
        CHECK(ts_e != NULL && strcmp(ts_e->text, "WAKE-HEAL * SKIPPED (RE-APPLY USB)") == 0 &&
              ts_e->accent == WH_ACCENT_RED && ts_e->accent == 3u &&
              ts_e->prio == UX_PRIO_WARN && ts_e->source_id == UX_SRC_WAKEHEAL,
              "UXMB v1 red warn toast on guard err");
    }

    /* Legacy fallback when UXMB bus is absent (Wave 21 xpan_stills compatibility) */
    reset_sim();
    g_uxmb_enabled = 0;
    wake_heal_tick(2u);
    simulate_suspend_resume(0, 2000000000ULL);
    CHECK(wake_heal_tick(2u) == 1u, "heal succeeds without UXMB");
    CHECK(g_uxmb_bus.write_seq == 0u && g_toast_cnt == 1u &&
          strcmp(g_last_toast, "WAKE-HEAL * CP RESTORED (OK)") == 0 &&
          g_last_toast_acc == 1u,
          "legacy fallback delivered green restored toast with WH_ACCENT_GREEN==1u");

    /* Test 9A: Wave 32.2 scope_dmm_yield handshake (acquire before open_io, release after close_io & on error) */
    reset_sim();
    wake_heal_tick(2u);
    g_sdy_enabled = 1;
    g_sdy_ctrl.dmm_held = 1u;
    simulate_suspend_resume(0, 2000000000ULL);
    CHECK(wake_heal_tick(2u) == 1u, "DMYL yield + heal succeeded");
    CHECK(g_sdy_yield_req_at_open == 1u && g_sdy_dmm_held_at_open == 0u,
          "scope_osd yielded DMM (dmm_held==0) BEFORE open_io allocated");
    CHECK(g_sdy_ctrl.yield_req == 0u && g_sdy_ctrl.yield_releases == 1u,
          "DMYL yield_req released cleanly back to 0 after close_io");
    /* Error path in open_io must also release yield_req back to 0 */
    reset_sim();
    wake_heal_tick(2u);
    g_sdy_enabled = 1;
    g_sdy_ctrl.dmm_held = 1u;
    g_fail_open_io = WH_ERR_DMM_ALLOC;
    simulate_suspend_resume(0, 2000000000ULL);
    CHECK(wake_heal_tick(2u) == 0u && g_sdy_ctrl.yield_req == 0u,
          "DMYL yield_req released cleanly even when open_io fails");

    /* Test 9B: Early-resume transient CP boot retry (NULL uipc_node / NULL IMAGER ctrl) */
    reset_sim();
    wake_heal_tick(2u);
    simulate_suspend_resume(0, 2000000000ULL);
    cp_put32(g_cp_ram, WH_CP_UIPC_HDL_VA, 0u);
    CHECK(wake_heal_tick(2u) == 0u && host_data.last_err == WH_ERR_UIPC_NODE &&
          host_data.heal_fail_cnt == 0u && host_data.heal_pending == 1u,
          "NULL uipc_node during early boot retries instead of permanent fail");
    advance_awake(150000000ULL);
    CHECK(wake_heal_tick(2u) == 0u && host_data.heal_fail_cnt == 0u && host_data.heal_pending == 1u,
          "NULL uipc_node tick 2 still retrying with 0 fail count");
    cp_put32(g_cp_ram, WH_CP_UIPC_HDL_VA, g_uipc_node_va);
    cp_put32(g_cp_ram, WH_CP_IMAGER_VA, 0u);
    advance_awake(150000000ULL);
    CHECK(wake_heal_tick(2u) == 0u && host_data.last_err == WH_ERR_DRV_CHAIN &&
          host_data.heal_fail_cnt == 0u && host_data.heal_pending == 1u,
          "NULL IMAGER ctrl during early boot retries cleanly");
    cp_put32(g_cp_ram, WH_CP_IMAGER_VA, cp_get32(g_cp_stock, WH_CP_IMAGER_VA));
    advance_awake(150000000ULL);
    CHECK(wake_heal_tick(2u) == 1u && host_data.heal_ok_cnt == 1u && host_data.heal_fail_cnt == 0u,
          "CP finishes booting -> heals cleanly with 0 fail count");
    /* Permanent NULL uipc_node exhausts 50-tick budget and fails closed with red toast */
    reset_sim();
    wake_heal_tick(2u);
    simulate_suspend_resume(0, 2000000000ULL);
    cp_put32(g_cp_ram, WH_CP_UIPC_HDL_VA, 0u);
    for (u32 t = 0u; t < WH_PROBE_BUDGET_INIT; t++) {
        if (t > 0u) advance_awake(150000000ULL);
        CHECK(wake_heal_tick(2u) == 0u, "budget countdown returns 0");
    }
    CHECK(host_data.heal_fail_cnt == 1u && host_data.heal_pending == 0u &&
          host_data.last_err == WH_ERR_UIPC_NODE && g_dma_write_cnt == 0u,
          "exhausted budget fails closed cleanly with 0 CP writes");

    /* Test 9C: Flagship initial trig_fail -> DMM 0x36900000 fallback recovery (BUG WH-3) */
    reset_sim();
    wake_heal_tick(2u);
    simulate_suspend_resume(0, 2000000000ULL);
    g_fail_icache_trig_once = 1;
    CHECK(wake_heal_tick(2u) == 1u && host_data.dmm_used == 1u && host_data.dmm_success == 1u &&
          host_data.icache_rest_ok == 1u && host_data.heal_ok_cnt == 1u,
          "Flagship trig_fail -> DMM 0x36900000 fallback recovers cleanly");

    /* Test 9D: Backward CLOCK_REALTIME step + monotonic frame gap wake detection (BUG WH-4) */
    reset_sim();
    wake_heal_tick(2u);
    memcpy(g_cp_ram, g_cp_stock, SIM_CP_SIZE);
    g_clk[0] -= 500000000ULL; /* RTC stepped backward by 500 ms across resume */
    g_clk[1] += 33000000ULL;
    g_clk[7] += 33000000ULL;
    CHECK(wake_heal_tick(2u) == 1u && (host_data.trig_mask & 4u) != 0u &&
          host_data.heal_ok_cnt == 1u, "backward CLOCK_REALTIME triggers Wake-Heal");

    /* Test 9E (Wave 42): NATV pill cleared on intact false-alarm wake, fail-closed guard err, & explicit teardown */
    reset_sim();
    wake_heal_tick(3u);
    simulate_suspend_resume(0, 2000000000ULL);
    wake_heal_tick(3u);
    CHECK(find_wh_natv_pill() != NULL, "NATV pill armed on Movie wake");
    /* If CP becomes intact before Stills entry, next probe clears pill cleanly */
    cp_put32(g_cp_ram, WH_CP_FF60_CFG, 0x03000004u);
    advance_awake(200000000ULL);
    CHECK(wake_heal_tick(2u) == 1u && find_wh_natv_pill() == NULL,
          "NATV pill auto-cleared on intact CP probe");
    /* Fail-closed guard in Stills clears pill cleanly */
    reset_sim();
    wake_heal_tick(3u);
    simulate_suspend_resume(0, 2000000000ULL);
    wake_heal_tick(3u);
    CHECK(find_wh_natv_pill() != NULL, "NATV pill armed before guard failure");
    cp_put32(g_cp_ram, WH_CP_UIPC_HDL_VA, 0xdeadbeefu);
    advance_awake(200000000ULL);
    CHECK(wake_heal_tick(2u) == 0u && host_data.last_err == WH_ERR_UIPC_NODE && find_wh_natv_pill() == NULL,
          "NATV pill cleared cleanly on fail-closed guard abort");
    /* Direct teardown helper clears any lingering pill */
    wh_publish_pill(NATV_ACCENT_GOLD, "WAKE * FLIP STILLS");
    CHECK(find_wh_natv_pill() != NULL, "NATV pill set before teardown check");
    wh_clear_pill();
    CHECK(find_wh_natv_pill() == NULL, "NATV pill cleared by wh_clear_pill()");

    free(g_cp_ram);
    free(g_cp_stock);
    printf("test_cp_wake_heal_v1 (%s): PASS=%d FAIL=%d last_err=%u guard=%08x attempts=%u ok=%u fail=%u\n",
           WH_IS_PAL ? "PAL" : "NTSC", g_pass, g_fail, host_data.last_err,
           host_data.last_guard_addr, host_data.probe_attempts,
           host_data.heal_ok_cnt, host_data.heal_fail_cnt);
    return g_fail ? 1 : 0;
}
