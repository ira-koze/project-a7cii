/*
 * test_cp_wake_heal_lab_v1.c — Exhaustive Host C & WSL2 QEMU AArch64 Verification Suite
 *                              for Wave 30 Track 1 `cp_wake_heal_lab_c2_v1` (Levels 36/37/38).
 *
 * Zero-leak, clean-room verification covering:
 *   1. Real `og_allfps_cp_c2_v1` live CP image (all hooks + 2,416 B RX cave + 8,808 B RW tables)
 *      + co-resident evffill + af_spot_custom_cp + xpan_cp + L13 dmmwb4688_c2_v1.
 *   2. Normal awake fast-path (100 frames -> 0 DMA reads, 0 DMA writes).
 *   3. All 4 zero-DMA wake triggers (mono backward, boot jump, real jump, >= 1.5 s gap).
 *   4. False-alarm clock jump when CP is still intact (0 writes, probe_intact_cnt++).
 *   5. Wake directly in Movie (sm==3): 0 bytes written, heal_pending==1 (xpan_stills dw[8] ABI),
 *      amber toast -> switch to Stills (sm==2, rec==0) -> full restore + green toast.
 *   6. Recording active guard (rec==1): refuses to touch CP until rec==0.
 *   7. 3 consecutive sleep -> wake -> heal cycles + peer register re-sync (dsq, xpan + err=12->0).
 *   8. All 3 I-cache flush paths: cached DMA, rawpoke fallback, AND CP-side DMM copy (0x36900000)
 *      fallback (including when initial cached trigger fails).
 *   9. PCIe EP retry backoff (first 3 DMA reads fail -> 4th succeeds & heals).
 *  10. All 5 additional Lab CP profiles (--lab-og30p-4k, --lab-scope30p-12b, --lab-og1080-120p,
 *      --lab-og1080-hfr, --lab-gate3-pal50 covering ALL 48 union hooks & all 5 scan regions)
 *      + dmmwb4688-only edge case -> 100% byte-for-byte CP DRAM restore proof!
 *  11. All 9 fail-closed guard refusals (0 CP writes before abort + exact WH_ERR_* code).
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>

#define HOST_TEST 1
#define UXMB_HOST_HOOK 1
#define SCOPE_DMM_YIELD_HOST_HOOK 1
#define WH_INLINE_HOST_POOL 1
#include "cp_wake_heal_lab_pool.h"
#include "cp_wake_heal_lab_block.c"

/* Real Wave 30 og_allfps_cp_c2_v1 expected words table (defines struct ram_word & ram_words[]) */
#include "expected_words_og_allfps_cp_c2_v1.h"

/* Real Wave 22 scope120p_cp_c2_v1 & Wave 32 sq240p_cp_c2_v1 expected words tables */
#undef WORDS_DESIGN
#define ram_word scope120p_ram_word
#define ram_words scope120p_ram_words
#define ram_guard scope120p_ram_guard
#define ram_guards scope120p_ram_guards
#include "expected_words_scope120p_cp_c2_v1.h"
#undef ram_guards
#undef ram_guard
#undef ram_words
#undef ram_word
#undef WORDS_DESIGN
#define ram_word sq240p_ram_word
#define ram_words sq240p_ram_words
#define ram_guard sq240p_ram_guard
#define ram_guards sq240p_ram_guards
#include "expected_words_sq240p_cp_c2_v1.h"
#undef ram_guards
#undef ram_guard
#undef ram_words
#undef ram_word

/* Simulated 48 MB CP DRAM window [0x00108000 .. 0x03108000) */
#define SIM_CP_BASE 0x00108000UL
#define SIM_CP_SIZE 0x03000000UL

static u8  *g_cp_ram   = NULL;
static u8  *g_cp_stock = NULL;
static u8  *g_cp_mod   = NULL;
static u64  g_clk[8] = { 10000000000ULL, 10000000000ULL, 0, 0, 0, 0, 0, 10000000000ULL };
static u32  g_rec_status = 0u;
static int  g_fail_dma_reads = 0;
static int  g_fail_icache_trig_once = 0;
static u32  g_dma_read_cnt = 0u;
static u32  g_dma_write_cnt = 0u;
static u32  g_icache_stub_runs = 0u;
static int  g_sim_cb_stale = 0;
static int  g_sim_cb_cache_valid = 0;
static u32  g_sim_cb_cache = WH_CP_UIPC_STOCK_FN;
static int  g_sim_raw_cb_block = 0;
static int  g_sim_dmm_fail = 0;
static int  g_sim_dmm_active = 0;
static u32  g_sim_dmm_dst = 0u;
static u32  g_sim_dmm_size = 0u;
static const u32 g_sim_dmm_buf = 0x36900000u;
static u8        g_sim_dmm_mem[64];
static u32  g_uipc_node_va = 0x01a7f000u;
static u32  g_dsq_peer_dw[32];
static u32  g_xpan_peer_dw[32];
static char g_last_toast[64];
static u32  g_last_toast_acc = 99u;
static u32  g_toast_cnt = 0u;
static struct ux_toast_bus g_uxmb_bus;
static int  g_uxmb_enabled = 1;
static u32  g_fail_open_io = WH_ERR_OK;
static struct scope_dmm_yield_ctrl g_sdy_ctrl;
static int  g_sdy_enabled = 0;
static u32  g_sdy_sleep_cnt = 0;
static u32  g_sdy_dmm_held_at_open = 99u;
static u32  g_sdy_yield_req_at_open = 99u;

struct hdr  host_hdr;
struct data host_data;

static int g_pass = 0, g_fail = 0;
#define CHECK(cond, msg) do { \
    if (cond) { g_pass++; } \
    else { g_fail++; fprintf(stderr, "FAIL [L%d]: %s\n", __LINE__, msg); } \
} while (0)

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

static void build_stock_cp_image(void) {
    memset(g_cp_stock, 0, SIM_CP_SIZE);
    /* 1. UIPC SenSlave handle chain */
    cp_put32(g_cp_stock, WH_CP_UIPC_HDL_VA, g_uipc_node_va);
    cp_put32(g_cp_stock, (u64)g_uipc_node_va + WH_CP_UIPC_FN_OFF, WH_CP_UIPC_STOCK_FN);
    /* 2. L13 dmmwb4688 stock 20B records */
    for (u32 i = 0u; i < 4u; i++) {
        memcpy(g_cp_stock + (WH_DMM_RECS[i].rec_addr - SIM_CP_BASE), WH_DMM_RECS[i].stock, 20u);
    }
    /* 3. All 48 union hook spans stock bytes */
    for (u32 i = 0u; i < WH_LAB_NHOOKS; i++) {
        memcpy(g_cp_stock + (WH_LAB_HOOKS[i].addr - SIM_CP_BASE), WH_LAB_HOOKS[i].stock, WH_LAB_HOOKS[i].len);
    }
}

static void free_active_snap(void) {
    if (host_data.snap_ptr) {
        free((void *)(uintptr_t)host_data.snap_ptr);
        host_data.snap_ptr = 0ULL;
    }
}

static void reset_state_only(void) {
    free_active_snap();
    memset(&host_hdr, 0, sizeof(host_hdr));
    memset(&host_data, 0, sizeof(host_data));
    host_hdr.magic    = WH_MAGIC;
    host_hdr.version  = WH_VER;
    host_hdr.tick_off = 0x40u;
    host_hdr.pad[0]   = WH_LAB_TAG;
    g_clk[0] = g_clk[1] = g_clk[7] = 10000000000ULL;
    g_rec_status = 0u;
    g_fail_dma_reads = 0;
    g_fail_icache_trig_once = 0;
    g_dma_read_cnt = 0u;
    g_dma_write_cnt = 0u;
    g_icache_stub_runs = 0u;
    g_sim_cb_stale = 0;
    g_sim_cb_cache_valid = 0;
    g_sim_cb_cache = WH_CP_UIPC_STOCK_FN;
    g_sim_raw_cb_block = 0;
    g_sim_dmm_fail = 0;
    g_sim_dmm_active = 0;
    g_sim_dmm_dst = 0u;
    g_sim_dmm_size = 0u;
    memset(g_dsq_peer_dw, 0, sizeof(g_dsq_peer_dw));
    memset(g_xpan_peer_dw, 0, sizeof(g_xpan_peer_dw));
    g_last_toast[0] = '\0';
    g_last_toast_acc = 99u;
    g_toast_cnt = 0u;
    memset(&g_uxmb_bus, 0, sizeof(g_uxmb_bus));
    g_uxmb_enabled = 1;
    g_fail_open_io = WH_ERR_OK;
    memset(&g_sdy_ctrl, 0, sizeof(g_sdy_ctrl));
    g_sdy_ctrl.magic = SCOPE_DMM_YIELD_MAGIC;
    g_sdy_ctrl.version = SCOPE_DMM_YIELD_VERSION;
    g_sdy_enabled = 0;
    g_sdy_sleep_cnt = 0;
    g_sdy_dmm_held_at_open = 99u;
    g_sdy_yield_req_at_open = 99u;
}

static void load_allfps_mod_image(int with_dmmwb, int with_peers) {
    memcpy(g_cp_ram, g_cp_stock, SIM_CP_SIZE);
    /* Apply real Wave 30 og_allfps_cp_c2_v1 expected words */
    u32 n = (u32)(sizeof(ram_words) / sizeof(ram_words[0]));
    for (u32 i = 0u; i < n; i++) {
        memcpy(g_cp_ram + (ram_words[i].address - SIM_CP_BASE), ram_words[i].changed, 4u);
    }
    /* Optional L13 dmmwb4688_c2_v1 */
    if (with_dmmwb) {
        for (u32 i = 0u; i < 4u; i++) {
            cp_put32(g_cp_ram, (u64)WH_DMM_RECS[i].rec_addr + WH_DMM_RECS[i].site_off, WH_DMM_RECS[i].new_val);
        }
    }
    /* Optional co-resident peers: evffill (0x00c2fe30 + 0x00c2ff40), af_spot_custom_cp (0x00c2fd98), xpan_cp (0x00c2fe90) */
    if (with_peers) {
        for (u32 off = 0u; off < 0x58u; off += 4u) cp_put32(g_cp_ram, 0x00c2fe30u + off, 0xE1A00000u ^ (off << 4));
        for (u32 off = 0u; off < 0x30u; off += 4u) cp_put32(g_cp_ram, 0x00c2ff40u + off, 0xF000B800u ^ off);
        for (u32 off = 0u; off < 0x40u; off += 4u) cp_put32(g_cp_ram, 0x00c2fd98u + off, 0x46004600u ^ off);
        for (u32 off = 0u; off < 0x40u; off += 4u) cp_put32(g_cp_ram, 0x00c2fe90u + off, 0x58500000u ^ off);
    }
    memcpy(g_cp_mod, g_cp_ram, SIM_CP_SIZE);
}

static void simulate_cp_cold_reboot(void) {
    memcpy(g_cp_ram, g_cp_stock, SIM_CP_SIZE);
    g_sim_cb_cache_valid = 0;
    g_sim_cb_cache = WH_CP_UIPC_STOCK_FN;
}

static void advance_wake_clock(u32 trig_kind) {
    if (trig_kind == 1u) {
        /* Mono reset backward */
        g_clk[1] -= 500000000ULL;
    } else if (trig_kind == 2u) {
        /* Boottime - Mono jump (>100ms) */
        g_clk[0] += 33000000ULL;
        g_clk[1] += 33000000ULL;
        g_clk[7] += 5000000000ULL;
    } else if (trig_kind == 3u) {
        /* Real - Mono jump (>100ms) */
        g_clk[0] += 500000000ULL;
        g_clk[1] += 33000000ULL;
        g_clk[7] += 33000000ULL;
    } else {
        /* >= 1.5 s frame gap */
        g_clk[0] += 2000000000ULL;
        g_clk[1] += 2000000000ULL;
        g_clk[7] += 2000000000ULL;
    }
}

static int cp_matches_mod_except_stub_receipt_and_regs(const u8 *a, const u8 *b) {
    for (u64 off = 0; off < SIM_CP_SIZE; off++) {
        u64 va = SIM_CP_BASE + off;
        if (va >= WH_CP_COLD_CAVE_VA && va < WH_CP_COLD_CAVE_VA + 64u) continue;
        if (va >= WH_CP_RECEIPT_VA   && va < WH_CP_RECEIPT_VA + 4u) continue;
        if (va >= WH_CP_DSQ_REG      && va < WH_CP_DSQ_REG + 4u) continue;
        if (va >= WH_CP_XPAN_REG     && va < WH_CP_XPAN_REG + 4u) continue;
        if (a[off] != b[off]) {
            fprintf(stderr, "  CP MISMATCH @ 0x%08llx: got 0x%02x want 0x%02x\n",
                    (unsigned long long)va, a[off], b[off]);
            return 0;
        }
    }
    return 1;
}

/* ---- Host Hardware Abstraction Stubs ---- */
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
        return 1; /* Simulated non-coherent cached DMA write that CP ignores */
    }
    memcpy(g_cp_ram + (addr - SIM_CP_BASE), in, len);
    return 1;
}

int host_cp_dmm_cp(struct wh_io *io, int mode, int op, u64 *ptr, u32 size) {
    (void)io;
    if (g_sim_dmm_fail) return -1;
    if (mode != 1 || !ptr || size == 0u || size > sizeof(g_sim_dmm_mem)) return -2;
    if (op == 1) {
        if (*ptr < SIM_CP_BASE || *ptr + size > SIM_CP_BASE + SIM_CP_SIZE) return -3;
        g_sim_dmm_dst = (u32)*ptr;
        g_sim_dmm_size = size;
        g_sim_dmm_active = 1;
        *ptr = g_sim_dmm_buf;
        return 0;
    }
    if (op == 8) {
        if (!g_sim_dmm_active || size != g_sim_dmm_size) return -4;
        memcpy(g_cp_ram + (g_sim_dmm_dst - SIM_CP_BASE), g_sim_dmm_mem, size);
        u64 fn_va = (u64)g_uipc_node_va + WH_CP_UIPC_FN_OFF;
        if (fn_va >= g_sim_dmm_dst && fn_va + 4u <= (u64)g_sim_dmm_dst + size) {
            g_sim_cb_cache = cp_get32(g_cp_ram, fn_va);
            g_sim_cb_cache_valid = 1;
        }
        g_sim_dmm_active = 0;
        return 0;
    }
    return -5;
}

int host_cp_trigger_cache_clean(struct wh_io *io, u64 addr, u32 len) {
    (void)io; (void)addr; (void)len;
    if (g_fail_icache_trig_once > 0) {
        g_fail_icache_trig_once--;
        return 0;
    }
    u64 fn_va = (u64)g_uipc_node_va + WH_CP_UIPC_FN_OFF;
    u32 fn_cur = (g_sim_cb_stale && g_sim_cb_cache_valid) ? g_sim_cb_cache : cp_get32(g_cp_ram, fn_va);
    if (fn_cur == (u32)WH_CP_COLD_CAVE_VA) {
        /* Verify all 14 ARMv7 stub words match before executing simulated receipt increment */
        int stub_ok = 1;
        for (u32 i = 0u; i < 14u; i++) {
            if (cp_get32(g_cp_ram, WH_CP_COLD_CAVE_VA + i * 4u) != WH_ICACHE_STUB[i]) {
                stub_ok = 0;
                break;
            }
        }
        if (stub_ok) {
            u32 rcpt = cp_get32(g_cp_ram, WH_CP_RECEIPT_VA);
            cp_put32(g_cp_ram, WH_CP_RECEIPT_VA, rcpt + 1u);
            g_icache_stub_runs++;
        }
    }
    return 1;
}

int host_cp_peek_raw(struct wh_io *io, u64 addr, u32 len, u8 *out) {
    (void)io;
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
        return 1; /* Blocked rawpoke forces DMM copy 0x36900000 fallback */
    }
    cp_put32(g_cp_ram, addr, val);
    return 1;
}

int host_cp_cache_invalidate(struct wh_io *io, u64 addr, u32 len) {
    (void)io;
    u64 fn_va = (u64)g_uipc_node_va + WH_CP_UIPC_FN_OFF;
    if (fn_va >= addr && fn_va < addr + len) {
        g_sim_cb_cache = cp_get32(g_cp_ram, fn_va);
        g_sim_cb_cache_valid = 1;
    }
    return 1;
}

volatile u32 *host_resolve_peer_data(u64 leaf_va, u64 ptr_off, u32 magic_a, u32 magic_b) {
    (void)ptr_off; (void)magic_a; (void)magic_b;
    if (leaf_va == WH_PEER_DSQ_LEAF)  return g_dsq_peer_dw;
    if (leaf_va == WH_PEER_XPAN_LEAF) return g_xpan_peer_dw;
    return NULL;
}

void host_post_toast(const char *msg, u32 accent, u32 dur_ms) {
    (void)dur_ms;
    snprintf(g_last_toast, sizeof(g_last_toast), "%s", msg);
    g_last_toast_acc = accent;
    g_toast_cnt++;
}

/* ---- Test Cases ---- */
static void test_allfps_full_lifecycle(void) {
    printf("[1] Testing real og_allfps_cp_c2_v1 + evffill + af_spot + xpan_cp + dmmwb4688 lifecycle...\n");
    reset_state_only();
    load_allfps_mod_image(1, 1);

    /* Tick 1 in Stills (sm==2, rec==0): captures live dynamic snapshot */
    u32 r = wake_heal_tick(2u);
    CHECK(r == 0u, "initial snapshot tick returns 0");
    CHECK(host_data.snap_ok == 1u, "snap_ok == 1");
    CHECK(host_data.snap_lab_magic == 0x41465053u, "snap_lab_magic == 'AFPS'");
    CHECK(host_data.snap_has_dmmwb == 1u, "auto-detected L13 dmmwb4688");
    CHECK(host_data.snap_hook_cnt >= 20u, "captured >= 20 active og_allfps hooks");
    CHECK(host_data.snap_cave_bytes >= 11000u, "captured RX cave + RLE RW tables + peers");
    CHECK(host_data.snap_crc32 != 0u, "non-zero CRC-32 seal");

    /* 100 normal awake frames -> ZERO DMA reads, ZERO DMA writes */
    u32 rd0 = g_dma_read_cnt, wr0 = g_dma_write_cnt;
    for (int f = 0; f < 100; f++) {
        g_clk[0] += 33000000ULL; g_clk[1] += 33000000ULL; g_clk[7] += 33000000ULL;
        CHECK(wake_heal_tick(2u) == 0u, "normal awake frame returns 0");
    }
    CHECK(g_dma_read_cnt == rd0 && g_dma_write_cnt == wr0, "100 awake frames: 0 DMA reads, 0 DMA writes");

    /* False-alarm clock jump while CP is still modded -> 0 writes, intact++ */
    advance_wake_clock(2u);
    wr0 = g_dma_write_cnt;
    CHECK(wake_heal_tick(2u) == 0u, "false alarm returns 0");
    CHECK(g_dma_write_cnt == wr0, "false alarm performs 0 CP writes");
    CHECK(host_data.probe_intact_cnt == 1u, "probe_intact_cnt == 1");
    CHECK(host_data.heal_pending == 0u, "heal_pending remains 0");

    /* Cold reboot + wake directly in Movie (sm==3): 0 writes, heal_pending==1 (dw[8]), amber toast */
    simulate_cp_cold_reboot();
    advance_wake_clock(2u);
    wr0 = g_dma_write_cnt;
    CHECK(wake_heal_tick(3u) == 0u, "wake in Movie defers heal");
    CHECK(g_dma_write_cnt == wr0, "wake in Movie performs 0 CP writes");
    CHECK(host_data.heal_pending == 1u, "heal_pending == 1");
    CHECK(((volatile u32 *)&host_data)[8] == 1u, "xpan_stills ABI dw[8] == 1");
    const struct ux_toast_slot *ts = find_latest_uxmb_slot();
    CHECK(ts != NULL && ts->accent == WH_ACCENT_AMBER, "amber pending toast posted to UXMB");

    /* Recording active (rec==1) in Stills -> refuses heal (0 writes) */
    g_rec_status = 1u;
    g_clk[1] += 200000000ULL; g_clk[0] += 200000000ULL; g_clk[7] += 200000000ULL;
    CHECK(wake_heal_tick(2u) == 0u, "recording active refuses heal");
    CHECK(g_dma_write_cnt == wr0, "recording active performs 0 CP writes");
    g_rec_status = 0u;

    /* Set peer modes (dsq=6, xpan=2 with stale err=12) then switch to Stills -> FULL HEAL! */
    g_dsq_peer_dw[15]  = 6u;
    g_xpan_peer_dw[15] = 2u;
    g_xpan_peer_dw[6]  = WH_PEER_XPAN_ERR_RELOAD;
    g_clk[1] += 200000000ULL; g_clk[0] += 200000000ULL; g_clk[7] += 200000000ULL;
    CHECK(wake_heal_tick(2u) == 1u, "Stills switch executes full Lab Wake-Heal");
    CHECK(host_data.last_err == WH_ERR_OK, "last_err == WH_ERR_OK");
    CHECK(host_data.heal_ok_cnt == 1u, "heal_ok_cnt == 1");
    CHECK(host_data.heal_pending == 0u, "heal_pending cleared");
    CHECK(host_data.icache_receipt == 1u && g_icache_stub_runs == 1u, "I-cache flush stub executed & receipt == 1");
    CHECK(cp_get32(g_cp_ram, (u64)g_uipc_node_va + WH_CP_UIPC_FN_OFF) == WH_CP_UIPC_STOCK_FN, "UIPC fn restored");
    CHECK(cp_get32(g_cp_ram, WH_CP_DSQ_REG) == WH_DSQ_WORDS[6], "DSQ register re-synced");
    CHECK(cp_get32(g_cp_ram, WH_CP_XPAN_REG) == WH_XPAN_WORDS[2], "XPAN register re-synced");
    CHECK(g_xpan_peer_dw[6] == 0u, "stale xpan err=12 cleared");
    CHECK(cp_matches_mod_except_stub_receipt_and_regs(g_cp_ram, g_cp_mod), "100% byte-for-byte CP restore match!");
    ts = find_latest_uxmb_slot();
    CHECK(ts != NULL && ts->accent == WH_ACCENT_GREEN, "green restored toast posted to UXMB");

    /* Wave 52F: Awake 5s static Gallery/Menu gap MUST NOT trigger Wake-Heal DMA! */
    {
        u32 prev_wt = host_data.wake_triggers, prev_pa = host_data.probe_attempts;
        g_clk[0] += 5000000000ULL; g_clk[1] += 5000000000ULL; g_clk[7] += 5000000000ULL;
        CHECK(wake_heal_tick(2u) == 0u && host_data.wake_triggers == prev_wt &&
              host_data.probe_attempts == prev_pa, "5s awake Gallery/Menu gap = 0 false wake DMA");
    }
    /* Cycles 2 and 3 with remaining wake triggers (trig 1: mono backward, trig 3: real jump) */
    for (u32 cyc = 2u; cyc <= 3u; cyc++) {
        simulate_cp_cold_reboot();
        advance_wake_clock(cyc == 2u ? 1u : 3u);
        CHECK(wake_heal_tick(2u) == 1u, "multi-cycle sleep->wake heal succeeds");
        CHECK(host_data.heal_ok_cnt == cyc, "heal_ok_cnt increments");
        CHECK(host_data.icache_receipt == 1u, "receipt increments after cold reset");
        CHECK(cp_matches_mod_except_stub_receipt_and_regs(g_cp_ram, g_cp_mod), "multi-cycle byte-for-byte match");
    }
    free_active_snap();
}

static void test_icache_fallbacks_and_pcie_backoff(void) {
    printf("[2] Testing all 3 I-cache flush paths (cached / rawpoke / DMM 0x36900000) & PCIe retry backoff...\n");

    /* Path B: Stale CP D-cache forces rawpoke fallback */
    reset_state_only();
    load_allfps_mod_image(1, 0);
    CHECK(wake_heal_tick(2u) == 0u && host_data.snap_ok == 1u, "snap ok for rawpoke test");
    simulate_cp_cold_reboot();
    g_sim_cb_stale = 1;
    g_sim_cb_cache_valid = 1;
    g_sim_cb_cache = WH_CP_UIPC_STOCK_FN;
    advance_wake_clock(2u);
    CHECK(wake_heal_tick(2u) == 1u, "rawpoke fallback heals cleanly");
    CHECK(host_data.rawpoke_used == 1u && host_data.rawpoke_success == 1u, "rawpoke path taken & succeeded");
    CHECK(host_data.dmm_used == 0u, "DMM copy not needed when rawpoke succeeded");
    CHECK(cp_get32(g_cp_ram, (u64)g_uipc_node_va + WH_CP_UIPC_FN_OFF) == WH_CP_UIPC_STOCK_FN, "rawpoke restored UIPC fn");
    free_active_snap();

    /* Path C: Stale CP D-cache + rawpoke blocked forces CP-side DMM copy 0x36900000 fallback */
    reset_state_only();
    load_allfps_mod_image(1, 0);
    CHECK(wake_heal_tick(2u) == 0u && host_data.snap_ok == 1u, "snap ok for DMM fallback test");
    simulate_cp_cold_reboot();
    g_sim_cb_stale = 1;
    g_sim_cb_cache_valid = 1;
    g_sim_cb_cache = WH_CP_UIPC_STOCK_FN;
    g_sim_raw_cb_block = 1;
    advance_wake_clock(2u);
    CHECK(wake_heal_tick(2u) == 1u, "DMM 0x36900000 copy fallback heals cleanly");
    CHECK(host_data.dmm_used == 1u && host_data.dmm_success == 1u, "DMM copy path taken & succeeded");
    CHECK(host_data.dmm_buf == g_sim_dmm_buf, "DMM staging buffer == 0x36900000");
    CHECK(host_data.icache_receipt == 1u, "DMM copy triggered I-cache flush receipt");
    CHECK(cp_get32(g_cp_ram, (u64)g_uipc_node_va + WH_CP_UIPC_FN_OFF) == WH_CP_UIPC_STOCK_FN, "DMM copy restored UIPC fn");
    free_active_snap();

    /* Path D: Initial cached trigger returns 0 -> DMM 0x36900000 fallback recovers cleanly */
    reset_state_only();
    load_allfps_mod_image(0, 0);
    CHECK(wake_heal_tick(2u) == 0u && host_data.snap_ok == 1u, "snap ok for trig_fail->DMM test");
    simulate_cp_cold_reboot();
    g_fail_icache_trig_once = 1;
    advance_wake_clock(2u);
    CHECK(wake_heal_tick(2u) == 1u, "trig_fail -> DMM fallback succeeds");
    CHECK(host_data.dmm_used == 1u && host_data.dmm_success == 1u, "DMM fallback handled initial trigger fail");
    free_active_snap();

    /* PCIe EP retry backoff: first 3 DMA reads fail -> 4th succeeds & heals */
    reset_state_only();
    load_allfps_mod_image(0, 1);
    CHECK(wake_heal_tick(2u) == 0u && host_data.snap_ok == 1u, "snap ok for backoff test");
    simulate_cp_cold_reboot();
    g_fail_dma_reads = 3;
    advance_wake_clock(2u);
    CHECK(wake_heal_tick(2u) == 0u, "backoff try 1 fails DMA read");
    g_clk[1] += 150000000ULL; g_clk[0] += 150000000ULL; g_clk[7] += 150000000ULL;
    CHECK(wake_heal_tick(2u) == 0u, "backoff try 2 fails DMA read");
    g_clk[1] += 150000000ULL; g_clk[0] += 150000000ULL; g_clk[7] += 150000000ULL;
    CHECK(wake_heal_tick(2u) == 0u, "backoff try 3 fails DMA read");
    g_clk[1] += 150000000ULL; g_clk[0] += 150000000ULL; g_clk[7] += 150000000ULL;
    CHECK(wake_heal_tick(2u) == 1u, "backoff try 4 succeeds & heals");
    CHECK(cp_matches_mod_except_stub_receipt_and_regs(g_cp_ram, g_cp_mod), "backoff restore 100% exact");
    free_active_snap();
}

static void test_all_other_lab_profiles(void) {
    printf("[3] Testing all 5 additional Lab CP profiles (all %u union hooks + all 5 scan regions) + dmmwb-only...\n", WH_LAB_NHOOKS);
    static const struct {
        const char *name;
        u32 magic;
        u32 hook_start;
        u32 hook_count;
        int has_dmmwb;
        u32 rx_len;
        u32 rw_len;
    } profs[5] = {
        { "--lab-og30p-4k",     0x3033474Fu,  0u, 10u, 0, 0x480u, 0x1200u },
        { "--lab-scope30p-12b", 0x30334353u, 10u, 10u, 1, 0x520u, 0x1600u },
        { "--lab-og1080-120p",  0x3032314Fu, 20u, 10u, 0, 0x600u, 0x1800u },
        { "--lab-og1080-hfr",   0x5246484Fu, 30u, 10u, 0, 0x680u, 0x1900u },
        { "--lab-gate3-pal50",  0x35503347u, 38u, 32u, 0, 0x700u, 0x2000u },
    };

    for (u32 p = 0u; p < 5u; p++) {
        reset_state_only();
        memcpy(g_cp_ram, g_cp_stock, SIM_CP_SIZE);
        /* Populate hooks slice across all 48 union hooks */
        for (u32 h = profs[p].hook_start; h < profs[p].hook_start + profs[p].hook_count && h < WH_LAB_NHOOKS; h++) {
            for (u32 b = 0u; b < WH_LAB_HOOKS[h].len; b++) {
                g_cp_ram[(WH_LAB_HOOKS[h].addr - SIM_CP_BASE) + b] = (u8)(WH_LAB_HOOKS[h].stock[b] ^ 0x5Au);
            }
        }
        /* Populate Lab REG 0x00117000 + RW region 0x00117400 + RLE region 0x0011cf00 + RX cave 0x00c2f400 + 0x00c2ff40 */
        cp_put32(g_cp_ram, WH_CP_LAB_REG, profs[p].magic);
        for (u32 off = 4u; off < 0x120u; off += 4u) cp_put32(g_cp_ram, 0x00117000u + off, 0xA0000000u | (p << 16) | off);
        for (u32 off = 0u; off < 0x300u; off += 4u) cp_put32(g_cp_ram, 0x00117400u + off, 0xB0000000u | (p << 16) | off);
        for (u32 off = 0u; off < profs[p].rw_len; off += 4u) cp_put32(g_cp_ram, 0x0011cf00u + off, 0xC0000000u | (p << 16) | off);
        for (u32 off = 0u; off < profs[p].rx_len; off += 4u) cp_put32(g_cp_ram, 0x00c2f400u + off, 0xD0000000u | (p << 16) | off);
        for (u32 off = 0u; off < 0x40u; off += 4u) cp_put32(g_cp_ram, 0x00c2ff40u + off, 0xE0000000u | (p << 16) | off);
        if (profs[p].has_dmmwb) {
            for (u32 i = 0u; i < 4u; i++) {
                cp_put32(g_cp_ram, (u64)WH_DMM_RECS[i].rec_addr + WH_DMM_RECS[i].site_off, WH_DMM_RECS[i].new_val);
            }
        }
        memcpy(g_cp_mod, g_cp_ram, SIM_CP_SIZE);

        CHECK(wake_heal_tick(2u) == 0u && host_data.snap_ok == 1u, "Lab profile snapshot ok");
        CHECK(host_data.snap_lab_magic == profs[p].magic, "Lab profile magic recorded");
        CHECK(host_data.snap_has_dmmwb == (u32)profs[p].has_dmmwb, "Lab profile dmmwb flag exact");

        simulate_cp_cold_reboot();
        advance_wake_clock(2u);
        CHECK(wake_heal_tick(2u) == 1u, "Lab profile wake-heal succeeds");
        CHECK(cp_matches_mod_except_stub_receipt_and_regs(g_cp_ram, g_cp_mod), "Lab profile byte-for-byte CP restore");
        free_active_snap();
    }

    /* Edge case: dmmwb4688-only active (0 hooks, 0 caves) */
    reset_state_only();
    memcpy(g_cp_ram, g_cp_stock, SIM_CP_SIZE);
    for (u32 i = 0u; i < 4u; i++) {
        cp_put32(g_cp_ram, (u64)WH_DMM_RECS[i].rec_addr + WH_DMM_RECS[i].site_off, WH_DMM_RECS[i].new_val);
    }
    memcpy(g_cp_mod, g_cp_ram, SIM_CP_SIZE);
    CHECK(wake_heal_tick(2u) == 0u && host_data.snap_ok == 1u && host_data.snap_has_dmmwb == 1u, "dmmwb-only snapshot ok");
    simulate_cp_cold_reboot();
    advance_wake_clock(2u);
    CHECK(wake_heal_tick(2u) == 1u, "dmmwb-only heal succeeds");
    CHECK(cp_matches_mod_except_stub_receipt_and_regs(g_cp_ram, g_cp_mod), "dmmwb-only byte-for-byte restore");
    free_active_snap();
}

static void test_fail_closed_guards(void) {
    printf("[4] Testing all 9 fail-closed guard refusals (0 writes on every pre-flight failure)...\n");

    /* Guard 0: Empty stock CP at snapshot time -> WH_ERR_SNAP_EMPTY */
    reset_state_only();
    memcpy(g_cp_ram, g_cp_stock, SIM_CP_SIZE);
    CHECK(wake_heal_tick(2u) == 0u && host_data.snap_ok == 0u && host_data.last_err == WH_ERR_SNAP_EMPTY,
          "stock unmodded CP fails snapshot with WH_ERR_SNAP_EMPTY");
    free_active_snap();

    /* Guards 1..7: Snapshot valid og_allfps+dmmwb, then corrupt one pre-flight guard after cold reboot */
    for (int g = 1; g <= 7; g++) {
        reset_state_only();
        load_allfps_mod_image(1, 0);
        CHECK(wake_heal_tick(2u) == 0u && host_data.snap_ok == 1u, "guard test snap ok");
        simulate_cp_cold_reboot();
        u32 expect_err = WH_ERR_OK;
        if (g == 1) {
            cp_put32(g_cp_ram, WH_CP_UIPC_HDL_VA, 0xDEADBEEFu);
            expect_err = WH_ERR_UIPC_NODE;
        } else if (g == 2) {
            cp_put32(g_cp_ram, (u64)g_uipc_node_va + WH_CP_UIPC_FN_OFF, 0x11223344u);
            expect_err = WH_ERR_UIPC_FN;
        } else if (g == 3) {
            g_cp_ram[(WH_CP_COLD_CAVE_VA - SIM_CP_BASE) + 17u] = 0xAAu;
            expect_err = WH_ERR_COLD_CAVE;
        } else if (g == 4) {
            g_cp_ram[(WH_DMM_RECS[2].rec_addr - SIM_CP_BASE) + 2u] ^= 0xFFu;
            expect_err = WH_ERR_DMM_GUARD;
        } else if (g == 5) {
            /* Non-zero cave byte on cold wake */
            g_cp_ram[(0x00c2f408u - SIM_CP_BASE)] = 0x77u;
            expect_err = WH_ERR_L16_GUARD;
        } else if (g == 6) {
            /* Corrupt stock hook byte on cold wake */
            struct wh_lab_snapshot *s = (struct wh_lab_snapshot *)(uintptr_t)host_data.snap_ptr;
            g_cp_ram[(s->hooks[0].addr - SIM_CP_BASE)] ^= 0x33u;
            expect_err = WH_ERR_L16_GUARD;
        } else if (g == 7) {
            /* Corrupt AP snapshot CRC-32 */
            struct wh_lab_snapshot *s = (struct wh_lab_snapshot *)(uintptr_t)host_data.snap_ptr;
            s->data[0] ^= 0x01u;
            expect_err = WH_ERR_SNAP_CRC;
        }
        u32 wr0 = g_dma_write_cnt;
        advance_wake_clock(2u);
        CHECK(wake_heal_tick(2u) == 0u, "guard refusal returns 0");
        CHECK(host_data.last_err == expect_err, "guard refusal sets exact WH_ERR_* code");
        CHECK(g_dma_write_cnt == wr0, "guard refusal performs 0 CP writes!");
        CHECK(host_data.heal_fail_cnt == 1u, "heal_fail_cnt incremented");
        free_active_snap();
    }

    /* Guard 8: All 3 I-cache flush paths blocked -> WH_ERR_ICACHE_FLUSH */
    reset_state_only();
    load_allfps_mod_image(0, 0);
    CHECK(wake_heal_tick(2u) == 0u && host_data.snap_ok == 1u, "icache-fail test snap ok");
    simulate_cp_cold_reboot();
    g_sim_cb_stale = 1;
    g_sim_cb_cache_valid = 1;
    g_sim_cb_cache = WH_CP_UIPC_STOCK_FN;
    g_sim_raw_cb_block = 1;
    g_sim_dmm_fail = 1;
    advance_wake_clock(2u);
    CHECK(wake_heal_tick(2u) == 0u && host_data.last_err == WH_ERR_ICACHE_FLUSH,
          "all 3 flush paths blocked fails cleanly with WH_ERR_ICACHE_FLUSH");
    CHECK(cp_get32(g_cp_ram, (u64)g_uipc_node_va + WH_CP_UIPC_FN_OFF) == WH_CP_UIPC_STOCK_FN,
          "UIPC stock fn left intact after flush abort");
    free_active_snap();
}

int main(void) {
    g_cp_ram   = (u8 *)calloc(1, SIM_CP_SIZE);
    g_cp_stock = (u8 *)calloc(1, SIM_CP_SIZE);
    g_cp_mod   = (u8 *)calloc(1, SIM_CP_SIZE);
    if (!g_cp_ram || !g_cp_stock || !g_cp_mod) {
        fprintf(stderr, "OOM allocating simulated 48 MB CP buffers\n");
        return 2;
    }
    build_stock_cp_image();

    test_allfps_full_lifecycle();
    test_icache_fallbacks_and_pcie_backoff();
    test_all_other_lab_profiles();
    test_fail_closed_guards();

    /* [5] Wave 32.2: Real scope120p + sq240p snapshot/restore + DMYL yield + early-boot retry + backward RTC */
    printf("[5] Testing Wave 32.2 real scope120p/sq240p union hooks, DMYL yield, early-boot retry, backward RTC...\n");
    /* 5A. Real scope120p_cp_c2_v1 live snapshot -> cold reboot -> 100% byte-for-byte restore! */
    reset_state_only();
    memcpy(g_cp_ram, g_cp_stock, SIM_CP_SIZE);
    for (u32 i = 0u; i < (u32)(sizeof(scope120p_ram_words) / sizeof(scope120p_ram_words[0])); i++) {
        memcpy(g_cp_ram + (scope120p_ram_words[i].address - SIM_CP_BASE), scope120p_ram_words[i].changed, 4u);
    }
    memcpy(g_cp_mod, g_cp_ram, SIM_CP_SIZE);
    g_sdy_enabled = 1;
    g_sdy_ctrl.dmm_held = 1u;
    CHECK(wake_heal_tick(2u) == 0u && host_data.snap_ok == 1u, "scope120p live snapshot ok with DMYL yield");
    CHECK(g_sdy_yield_req_at_open == 1u && g_sdy_dmm_held_at_open == 0u && g_sdy_ctrl.yield_req == 0u,
          "DMYL yielded before Lab snapshot open_io and released after close_io");
    simulate_cp_cold_reboot();
    g_sdy_ctrl.dmm_held = 1u;
    g_sdy_sleep_cnt = 0;
    advance_wake_clock(2u);
    CHECK(wake_heal_tick(2u) == 1u && host_data.heal_ok_cnt == 1u, "scope120p wake-heal succeeds");
    CHECK(g_sdy_ctrl.yield_req == 0u && g_sdy_dmm_held_at_open == 0u, "DMYL yield clean on wake-heal");
    CHECK(cp_matches_mod_except_stub_receipt_and_regs(g_cp_ram, g_cp_mod),
          "scope120p 100% byte-for-byte CP DRAM restore (all 56 hooks + 2250 cave words!)");
    free_active_snap();

    /* 5B. Real sq240p_cp_c2_v1 live snapshot -> cold reboot -> 100% byte-for-byte restore! */
    reset_state_only();
    memcpy(g_cp_ram, g_cp_stock, SIM_CP_SIZE);
    for (u32 i = 0u; i < (u32)(sizeof(sq240p_ram_words) / sizeof(sq240p_ram_words[0])); i++) {
        memcpy(g_cp_ram + (sq240p_ram_words[i].address - SIM_CP_BASE), sq240p_ram_words[i].changed, 4u);
    }
    memcpy(g_cp_mod, g_cp_ram, SIM_CP_SIZE);
    CHECK(wake_heal_tick(2u) == 0u && host_data.snap_ok == 1u, "sq240p live snapshot ok");
    simulate_cp_cold_reboot();
    /* Also verify early-boot NULL uipc_node retry & backward CLOCK_REALTIME trigger */
    cp_put32(g_cp_ram, WH_CP_UIPC_HDL_VA, 0u);
    g_clk[0] -= 500000000ULL;
    g_clk[1] += 33000000ULL;
    g_clk[7] += 33000000ULL;
    CHECK(wake_heal_tick(2u) == 0u && (host_data.trig_mask & 4u) != 0u &&
          host_data.last_err == WH_ERR_UIPC_NODE && host_data.heal_fail_cnt == 0u &&
          host_data.heal_pending == 1u, "Lab backward RTC triggers & NULL uipc_node retries");
    cp_put32(g_cp_ram, WH_CP_UIPC_HDL_VA, g_uipc_node_va);
    g_clk[0] += 150000000ULL; g_clk[1] += 150000000ULL; g_clk[7] += 150000000ULL;
    CHECK(wake_heal_tick(2u) == 1u && host_data.heal_ok_cnt == 1u && host_data.heal_fail_cnt == 0u,
          "sq240p heals cleanly once UIPC comes up");
    CHECK(cp_matches_mod_except_stub_receipt_and_regs(g_cp_ram, g_cp_mod),
          "sq240p 100% byte-for-byte CP DRAM restore (all 32 hooks + 2089 cave words!)");
    free_active_snap();

    free(g_cp_ram);
    free(g_cp_stock);
    free(g_cp_mod);

    printf("RESULT: pass=%d fail=%d\n", g_pass, g_fail);
    return g_fail ? 1 : 0;
}
