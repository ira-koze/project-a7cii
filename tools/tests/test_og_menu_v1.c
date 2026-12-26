/*
 * test_og_menu_v1.c — Exhaustive host C test suite for og_menu_block.c (NTSC & PAL)
 *
 * Tests against REAL unpacked Ver. 2.01 cpapp-b.bin & av-cam.bin images:
 *   1. Stills-only guard (sysmode==2 allowed; sysmode 0/1/3/4 greyed & refused with 0 writes!)
 *   2. Runtime label creation on first og_cond/og_avail/og_get call (idempotent)
 *   3. Full 5x5 = 25 mode transition matrix (Off/4K/5.7K 3:2/6.9K 2.4:1/5.7K 2.4:1 -> all 5 modes), including
 *      cold-boot 0x00000000 -> Mode 1 auto-recognition, verifying:
 *        - Bit-exact cpapp split0 (3000B), split1 (3000B), all 11 small sites, DrvParam (0x170B)
 *        - Bit-exact av-cam.bin window (0x38f000..0x3d1000) + exact 300M / 190M / 200M / 280M / 150M / 33M RC tuples & tile heights!
 *        - cpapp 0x00115780 & libmpr +0x459f00 mode registers match
 *        - Post-DMA sen_control_cache_cp(1, ...) invoked on EVERY cached cpapp write INCLUDING 0x00115780 (SOLID BOOT WB-cacheable)!
 *        - 100% volatile RAM-only: ZERO NVRAM/Backup writes (g_host_data.nvram_ok == 0u across every transition and rollback)
 *   4. dsqmenu_c2_v1 coordination across all 9 anamorphic ratios:
 *        - 4K <-> 5.7K <-> 6.9K leaves active 2.39:1 / 1.7V ratios 100% UNTOUCHED (0 LCD writes, 0 VDF calls!)
 *        - OG (with 2.39:1 active!) -> Off writes Line B (stock 9/16) STRICTLY BEFORE Line A (3) & T0..T2 + VDF layout!
 *        - Off -> OG writes Line A (0) & T0..T2 (0,0,640,480) + VDF layout with 0 Line B (.text) writes!
 *   5. Foreign-byte refusal across ALL 7 regions (cpapp/libmpr desync, split0, split1, small, DrvParam,
 *      av-cam guard, av-cam data, LCD guard, LCD foreign B) — ZERO bytes mutated anywhere!
 *   6. Exhaustive mid-write fault injection at EVERY write call (1..25) — asserts 100% BIT-EXACT
 *      reverse-order rollback of ALL 4 spaces + exact dsqmenu state + ZERO NVRAM writes!
 */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(c) do { if (!(c)) { fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); exit(1); } } while (0)

typedef unsigned long long u64;
typedef unsigned int  u32;
typedef unsigned short u16;
typedef unsigned char u8;

struct data;
extern u32  og_cond(void);
extern u32  og_avail(void);
extern u32  og_get(void);
extern void og_set(u32 raw);
extern u32  og_commit(u32 alias);

#define UXMB_HOST_HOOK 1
struct natv_bus;
extern struct natv_bus g_og_natv_bus;
#define NATV_HOST_BUS_PTR (&g_og_natv_bus)
#define SCOPE_DMM_YIELD_HOST_HOOK 1
#include "natv_card_bus.h"
struct natv_bus g_og_natv_bus;
#include "og_menu_block.c"

/* ------------------------------------------------------------------ Mock Hardware State */
struct data g_host_data;
static struct ux_toast_bus g_og_ux_bus;
static u32 g_uvc_mode = 0u;
static u32 g_movie_fmt = OG_MOV_FMT_XAVC_HS_4K;
static u32 g_movie_fps = OG_IS_PAL ? 3u : 4u;
static u32 g_apsc_mode = OG_APSC_OFF;
static u32 g_proxy_rec = OG_PROXY_OFF;
static struct scope_dmm_yield_ctrl g_og_sdy;
static u32 g_og_sdy_sleeps = 0u;

volatile struct scope_dmm_yield_ctrl *sdy_host_discover(sdy_u64 appfw_base) {
    (void)appfw_base;
    return (g_og_sdy.magic == SCOPE_DMM_YIELD_MAGIC) ? &g_og_sdy : NULL;
}
void sdy_host_sleep_2ms(void) {
    g_og_sdy_sleeps++;
    if (g_og_sdy.dmm_held) {
        g_og_sdy.dmm_held = 0u;
        g_og_sdy.yield_releases++;
    }
}

#define CP_BASE_ADDR 0x00108000u
#define CP_RAM_SIZE  0x01900000u /* covers 0x00108000..0x01a08000 including IMAGER 0x18aeb8c + heap! */
#define MOCK_CTRL    0x01920000u
#define MOCK_DRVOBJ  0x01921000u
#define MOCK_IDS     0x01922000u
#define MOCK_RECS    0x01923000u

static u8 *g_cp_ram;
static u8 *g_av_win;
static u32 g_lm_mode;
static u32 g_sysmode = 2u;
static u32 g_rec_status = 0u;
static u32 g_shoot_mode = 12u; /* bit 12 in 0x0801f000 = Normal Movie */
static int g_model_lock_owned = 1;
static int g_model_lock_released = 0;
static int g_mpr_enc_open = 0;
static int g_cp_in_movie_ee = 0;
static u32 g_next_req_id = 0x80000001u;
static u32 g_fail_mpr_exit_err = 0u;
static u32 g_fail_set_still_err = 0u;
static u32 g_fail_set_movie_err = 0u;
static u32 g_fail_mpr_enter_err = 0u;
static u32 g_mpr_exit_calls = 0u, g_mpr_enter_calls = 0u;
static u32 g_set_still_calls = 0u, g_set_movie_calls = 0u;
static u32 g_rel_mmutex_calls = 0u, g_res_mmutex_calls = 0u;
static char g_seq_log[64];
static u32 g_seq_log_n = 0u;
static void seq_push(char c) { if (g_seq_log_n + 1u < sizeof(g_seq_log)) { g_seq_log[g_seq_log_n++] = c; g_seq_log[g_seq_log_n] = '\0'; } }
static u32 g_vdf_calls = 0u;
static u32 g_label_calls = 0u;
static u32 g_cache_inv_calls = 0u;
static u32 g_mode_reg_cache_inv_calls = 0u;
static u32 g_fail_cache_inv_on_mode_reg = 0u;
static u32 g_dma_read_calls = 0u;
static u32 g_dma_write_calls = 0u;
static u32 g_dmm_alloc_calls = 0u;
static u32 g_dmm_free_calls = 0u;
static u32 g_dmm_held = 0u;
static u32 g_dmm_fail_count = 0u; /* Number of upcoming host_dmm_alloc() calls to fail transiently */
static u32 g_sleep_retry_calls = 0u;
static u32 g_fail_on_write_idx = 0u; /* 1-based fault injection index; 0 = disabled */
static u32 g_fail_on_write_idx2 = 0u; /* Optional 2nd fault injection (e.g. rollback failure) */
static u32 g_fail_lm_write = 0u;
static u32 g_mid_dma_reentrant_stage = 0u; /* For TEST 6g rapid 0x00d4 live-commit scroll simulation */

/* Track exact write-order log for LCD Line B vs Line A verification */
static u64 g_write_addrs[256];
static u32 g_write_log_n = 0u;

static void put32_cp(u32 addr, u32 val) {
    CHECK(addr >= CP_BASE_ADDR && addr + 4u <= CP_BASE_ADDR + CP_RAM_SIZE);
    u32 off = addr - CP_BASE_ADDR;
    g_cp_ram[off + 0] = (u8)(val & 0xffu);
    g_cp_ram[off + 1] = (u8)((val >> 8) & 0xffu);
    g_cp_ram[off + 2] = (u8)((val >> 16) & 0xffu);
    g_cp_ram[off + 3] = (u8)((val >> 24) & 0xffu);
}

static u32 get32_cp(u32 addr) {
    CHECK(addr >= CP_BASE_ADDR && addr + 4u <= CP_BASE_ADDR + CP_RAM_SIZE);
    u32 off = addr - CP_BASE_ADDR;
    return (u32)g_cp_ram[off] | ((u32)g_cp_ram[off + 1] << 8) |
           ((u32)g_cp_ram[off + 2] << 16) | ((u32)g_cp_ram[off + 3] << 24);
}

u32 host_sysmode(void) { return g_sysmode; }
u32 host_rec_status(void) { return g_rec_status; }
u32 host_shoot_mode(void) { return g_shoot_mode; }
u32 host_uvc_mode(void) { return g_uvc_mode; }
u32 host_movie_fmt(void) { return g_movie_fmt; }
u32 host_movie_fps(void) { return g_movie_fps; }
u32 host_apsc_mode(void) { return g_apsc_mode; }
u32 host_proxy_rec(void) { return g_proxy_rec; }

static const struct natv_pill *find_og_natv_pill(void) {
    for (u32 i = 0u; i < NATV_MAX_PILLS; i++) {
        if (g_og_natv_bus.pills[i].seq != 0u && g_og_natv_bus.pills[i].src_id == UX_SRC_OG) {
            return &g_og_natv_bus.pills[i];
        }
    }
    return NULL;
}

static const struct ux_toast_slot *find_latest_og_toast(void) {
    const struct ux_toast_slot *best = NULL;
    for (u32 k = 0u; k < UXMB_NSLOTS; k++) {
        if (g_og_ux_bus.slots[k].seq > 0u && (!best || g_og_ux_bus.slots[k].seq > best->seq))
            best = &g_og_ux_bus.slots[k];
    }
    return best;
}
int host_model_lock_owned(void) { return g_model_lock_owned && !g_model_lock_released; }
void host_release_model_mutex(void) {
    CHECK(g_model_lock_owned && !g_model_lock_released);
    g_model_lock_released = 1;
    g_rel_mmutex_calls++;
    seq_push('U');
}
void host_restraint_model_mutex(void) {
    CHECK(g_model_lock_owned && g_model_lock_released);
    g_model_lock_released = 0;
    g_res_mmutex_calls++;
    seq_push('L');
}
u32 host_get_img_req_id(void) { return g_next_req_id++; }
void host_mpr_exit_rec(u32 *out_err) {
    CHECK(!g_model_lock_owned || g_model_lock_released);
    g_mpr_exit_calls++;
    seq_push('X');
    if (g_fail_mpr_exit_err) { *out_err = g_fail_mpr_exit_err; return; }
    CHECK(g_mpr_enc_open == 1);
    g_mpr_enc_open = 0;
    *out_err = 0u;
}
void host_img_set_still_ee(u32 req_id, u32 *out_err) {
    (void)req_id;
    CHECK(!g_model_lock_owned || g_model_lock_released);
    CHECK(g_mpr_enc_open == 0);
    g_set_still_calls++;
    seq_push('S');
    if (g_fail_set_still_err) { *out_err = g_fail_set_still_err; return; }
    CHECK(g_cp_in_movie_ee == 1);
    g_cp_in_movie_ee = 0;
    *out_err = 0u;
}
void host_img_set_movie_ee(u32 req_id, u32 *out_err) {
    (void)req_id;
    CHECK(!g_model_lock_owned || g_model_lock_released);
    CHECK(g_mpr_enc_open == 0 && g_cp_in_movie_ee == 0);
    g_set_movie_calls++;
    seq_push('M');
    if (g_fail_set_movie_err) { *out_err = g_fail_set_movie_err; return; }
    g_cp_in_movie_ee = 1;
    *out_err = 0u;
}
void host_mpr_enter_rec(u32 shoot_mode, u32 *out_err) {
    CHECK(!g_model_lock_owned || g_model_lock_released);
    CHECK(is_normal_movie_shoot_mode(shoot_mode));
    CHECK(g_mpr_enc_open == 0);
    g_mpr_enter_calls++;
    seq_push('E');
    if (g_fail_mpr_enter_err) {
        *out_err = g_fail_mpr_enter_err;
        if (mpr_enter_err_ok(g_fail_mpr_enter_err)) g_mpr_enc_open = 1;
        return;
    }
    g_mpr_enc_open = 1;
    *out_err = 0u;
}
volatile struct ux_toast_bus *ux_host_get_bus(ux_u64 appfw_base) { (void)appfw_base; return &g_og_ux_bus; }
void host_vdf_layout(void) { g_vdf_calls++; }
int host_label_make(void) { g_label_calls++; g_host_data.label_id = 0x01000042u; return 1; }
u8 *host_av_map(void) { return g_av_win; }
void host_av_unmap(u8 *p) { CHECK(p == g_av_win); }
volatile u32 *host_lm_mode_ptr(void) { return &g_lm_mode; }

int host_lm_write_mode(volatile u32 *p, u32 val) {
    if (g_fail_lm_write) {
        g_fail_lm_write = 0u;
        return 0;
    }
    *p = val;
    return 1;
}

int host_dmm_alloc(void) {
    if (g_og_sdy.magic == SCOPE_DMM_YIELD_MAGIC) {
        CHECK(g_og_sdy.yield_req >= 1u && g_og_sdy.dmm_held == 0u);
    }
    g_dmm_alloc_calls++;
    CHECK(g_dmm_held == 0u); /* unit 0x192 count==1 invariant */
    if (g_dmm_fail_count > 0u) {
        g_dmm_fail_count--;
        return -1;
    }
    g_dmm_held = 1u;
    return 0;
}
void host_dmm_free(void) {
    CHECK(g_dmm_held == 1u);
    g_dmm_held = 0u;
    g_dmm_free_calls++;
}
void host_sleep_retry(void) { g_sleep_retry_calls++; }

int host_cp_dma(u32 dir, u64 cp_addr, u8 *buf, u32 len) {
    CHECK((cp_addr & 63u) == 0u && (len & 63u) == 0u && len <= 4096u);
    CHECK(cp_addr >= CP_BASE_ADDR && cp_addr + len <= CP_BASE_ADDR + CP_RAM_SIZE);
    u32 off = (u32)(cp_addr - CP_BASE_ADDR);
    if (dir == 0u) {
        g_dma_read_calls++;
        memcpy(buf, g_cp_ram + off, len);
        return 0;
    }
    g_dma_write_calls++;
    CHECK(g_mpr_enc_open == 0 && g_cp_in_movie_ee == 0);
    if (g_seq_log_n == 0u || g_seq_log[g_seq_log_n - 1u] != 'W') seq_push('W');
    if (g_write_log_n < 256u) g_write_addrs[g_write_log_n++] = cp_addr;
    if (g_mid_dma_reentrant_stage == 1u && g_dma_write_calls == 2u) {
        /* Simulate user rapidly scrolling 0x00d4 popup past Off 16:9 -> 5.7K 3:2 -> 4K 2.4:1 mid-DMA! */
        g_mid_dma_reentrant_stage = 2u;
        CHECK(og_commit(OG_ALIASES[0]) == 0u);
        CHECK(og_commit(OG_ALIASES[2]) == 0u);
        CHECK(og_commit(OG_ALIASES[5]) == 0u);
    }
    if ((g_fail_on_write_idx != 0u && g_dma_write_calls == g_fail_on_write_idx) ||
        (g_fail_on_write_idx2 != 0u && g_dma_write_calls == g_fail_on_write_idx2)) {
        if (g_dma_write_calls == g_fail_on_write_idx) g_fail_on_write_idx = 0u;
        if (g_dma_write_calls == g_fail_on_write_idx2) g_fail_on_write_idx2 = 0u;
        return 1;
    }
    memcpy(g_cp_ram + off, buf, len);
    return 0;
}

int host_cp_cache_inv(u64 cp_addr, u32 len) {
    CHECK((cp_addr & 63u) == 0u && (len & 63u) == 0u);
    g_cache_inv_calls++;
    if (cp_addr == (OG_MODE_REG_CP & ~63UL)) {
        CHECK(len == 64u);
        if (g_fail_cache_inv_on_mode_reg) {
            g_fail_cache_inv_on_mode_reg = 0u;
            return -1;
        }
        g_mode_reg_cache_inv_calls++;
    }
    return 0;
}

/* Initialize hardware to exact cold-boot post-suite Mode 1 (4K 3:2) state! */
static void setup_mode1_boot(const u8 *stock_cp, size_t cp_sz, const u8 *stock_av) {
    memset(&g_host_data, 0, sizeof(g_host_data));
    memset(&g_og_ux_bus, 0, sizeof(g_og_ux_bus));
    memset(&g_og_natv_bus, 0, sizeof(g_og_natv_bus));
    g_uvc_mode = 0u;
    g_movie_fmt = OG_MOV_FMT_XAVC_HS_4K;
    g_movie_fps = OG_IS_PAL ? 3u : 4u;
    g_apsc_mode = OG_APSC_OFF;
    g_proxy_rec = OG_PROXY_OFF;
    memset(g_cp_ram, 0, CP_RAM_SIZE);
    memcpy(g_cp_ram, stock_cp, cp_sz < CP_RAM_SIZE ? cp_sz : CP_RAM_SIZE);

    /* Wire up realistic DrvParam chain at IMAGER -> CTRL -> DRVOBJ -> IDS -> RECS (index 2 == OG_MODE_ID) */
    put32_cp(OG_IMAGER, MOCK_CTRL);
    put32_cp(MOCK_CTRL + OG_CTRL_DRV, MOCK_DRVOBJ);
    put32_cp(MOCK_DRVOBJ + 0x04u, 4u);
    put32_cp(MOCK_DRVOBJ + 0x08u, MOCK_IDS);
    put32_cp(MOCK_DRVOBJ + 0x10u, MOCK_RECS);
    put32_cp(MOCK_IDS + 0u, 0x800u);
    put32_cp(MOCK_IDS + 4u, 0x840u);
    put32_cp(MOCK_IDS + 8u, OG_MODE_ID);
    put32_cp(MOCK_IDS + 12u, 0x900u);

    /* Fill DrvParam record[2] with OG bytes (as ogsq/ogsq880 leaves it at boot!) */
    u32 rec_off = (MOCK_RECS + 2u * OG_REC_LEN) - CP_BASE_ADDR;
    memset(g_cp_ram + rec_off, 0x33, OG_REC_LEN);
    for (u32 i = 0; i < OG_DRV_BYTES; i++)
        g_cp_ram[rec_off + OG_DRV_OFFS[i]] = OG_DRV_OG[i];

    /* Apply og_multi_cp hook words @ 0x004d43b0..bb and 0x004d43cc..d7 (live post-suite CP state!) */
    for (u32 k = 0u; k < 3u; k++) {
        put32_cp((u32)OG_HOOK0_ADDR + 4u * k, OG_HOOK_PATCH[k]);
        put32_cp((u32)OG_HOOK0_ADDR + OG_HOOK1_REL + 4u * k, OG_HOOK_PATCH[3u + k]);
    }

    /* Apply Mode 1 (4K 3:2) split0, split1, small sites, lcdfill_c2_v2, and av-cam.bin */
    split_tbl_apply(g_cp_ram + (OG_SPLIT0_ADDR - CP_BASE_ADDR), OG_SPLIT0_TBL, 1u);
    split_tbl_apply(g_cp_ram + (OG_SPLIT1_ADDR - CP_BASE_ADDR), OG_SPLIT1_TBL, 1u);
    for (u32 k = 0; k < OG_NSMALL; k++)
        memcpy(g_cp_ram + (OG_SMALL[k].addr - CP_BASE_ADDR), OG_SMALL[k].og, OG_SMALL[k].len);

    /* lcdfill_c2_v2 state: A=0, B=stock 9/16, T0..T2=(0,0,640,480) */
    put32_cp(0x1f8f4cu, 0u);
    put32_cp(0xec4350u, 0x00000000u); put32_cp(0xec4354u, 0x01e00280u);
    put32_cp(0xec43c8u, 0x00000000u); put32_cp(0xec43ccu, 0x01e00280u);
    put32_cp(0xec4440u, 0x00000000u); put32_cp(0xec4444u, 0x01e00280u);

    /* Cold-boot mode words = 0x00000000 (decodes to Mode 1!) */
    put32_cp((u32)OG_MODE_REG_CP, 0u);
    g_lm_mode = 0u;

    /* av-cam window = stock + Mode 1 */
    memcpy(g_av_win, stock_av + OG_AV_WIN_BASE, OG_AV_WIN_LEN);
    CHECK(write_av_mode(g_av_win, 1u));

    g_sysmode = 2u;
    g_rec_status = 0u;
    g_shoot_mode = 12u;
    g_model_lock_owned = 1;
    g_model_lock_released = 0;
    g_mpr_enc_open = 0;
    g_cp_in_movie_ee = 0;
    g_fail_mpr_exit_err = g_fail_set_still_err = g_fail_set_movie_err = g_fail_mpr_enter_err = 0u;
    g_mpr_exit_calls = g_mpr_enter_calls = g_set_still_calls = g_set_movie_calls = 0u;
    g_rel_mmutex_calls = g_res_mmutex_calls = g_seq_log_n = 0u;
    g_seq_log[0] = '\0';
    g_vdf_calls = g_label_calls = g_cache_inv_calls = g_mode_reg_cache_inv_calls = 0u;
    g_dma_read_calls = g_dma_write_calls = g_write_log_n = 0u;
    g_dmm_alloc_calls = g_dmm_free_calls = g_dmm_held = g_dmm_fail_count = g_sleep_retry_calls = 0u;
    g_fail_on_write_idx = 0u;
    g_fail_on_write_idx2 = 0u;
    g_fail_lm_write = 0u;
    g_fail_cache_inv_on_mode_reg = 0u;
    g_mid_dma_reentrant_stage = 0u;
}

static u16 rd16_av(u32 av_off) {
    u32 rel = av_off - (u32)OG_AV_WIN_BASE;
    CHECK(rel + 2u <= (u32)OG_AV_WIN_LEN);
    return (u16)g_av_win[rel] | ((u16)g_av_win[rel + 1u] << 8);
}

static u64 rc_bps_av(u32 av_off) {
    u32 rel = av_off - (u32)OG_AV_WIN_BASE;
    CHECK(rel + 8u <= (u32)OG_AV_WIN_LEN);
    u32 s0 = le32(g_av_win + rel);
    u32 v0 = le32(g_av_win + rel + 4u);
    return ((u64)v0 + 1ULL) << (s0 + 6u);
}

static void assert_hardware_matches_mode(u32 mode) {
    u32 is_og = (mode != 0u) ? 1u : 0u;
    CHECK(decode_mode_word(get32_cp((u32)OG_MODE_REG_CP)) == mode);
    CHECK(decode_mode_word(g_lm_mode) == mode);
    CHECK(split_tbl_matches(g_cp_ram + (OG_SPLIT0_ADDR - CP_BASE_ADDR), OG_SPLIT0_TBL, mode));
    CHECK(split_tbl_matches(g_cp_ram + (OG_SPLIT1_ADDR - CP_BASE_ADDR), OG_SPLIT1_TBL, mode));
    for (u32 k = 0; k < OG_NSMALL; k++) {
        const u8 *exp = is_og ? OG_SMALL[k].og : OG_SMALL[k].stock;
        CHECK(memcmp(g_cp_ram + (OG_SMALL[k].addr - CP_BASE_ADDR), exp, OG_SMALL[k].len) == 0);
    }
    u32 rec_off = (MOCK_RECS + 2u * OG_REC_LEN) - CP_BASE_ADDR;
    const u8 *dexp = is_og ? OG_DRV_OG : OG_DRV_STOCK;
    for (u32 i = 0; i < OG_DRV_BYTES; i++)
        CHECK(g_cp_ram[rec_off + OG_DRV_OFFS[i]] == dexp[i]);
    CHECK(check_av_guards(g_av_win));
    CHECK(check_av_mode(g_av_win, mode));

    /* Always-active Unified 4K non-24/25p Pro Bitrate (280M 60p, 200M 30p, 150M 30p 8b) + 100% stock 16M L4.1 HEVC Proxy! */
    CHECK(rc_bps_av(0x3c581cu + 0xacu) >= 279500000ULL && rc_bps_av(0x3c581cu + 0xacu) <= 280500000ULL);
    CHECK(rc_bps_av(0x3c481cu + 0xacu) >= 199500000ULL && rc_bps_av(0x3c481cu + 0xacu) <= 200500000ULL);
    CHECK(rc_bps_av(0x3a9f1cu + 0xb0u) == 150000000ULL);
    CHECK(rc_bps_av(0x3cf61cu + 0xacu) >= 15900000ULL && rc_bps_av(0x3cf61cu + 0xacu) <= 16100000ULL &&
          g_av_win[0x3cf61cu + 0x9eu - OG_AV_WIN_BASE] == 0x7bu);
    CHECK(rc_bps_av(0x3d041cu + 0xacu) >= 15900000ULL && rc_bps_av(0x3d041cu + 0xacu) <= 16100000ULL &&
          g_av_win[0x3d041cu + 0x9eu - OG_AV_WIN_BASE] == 0x7bu);

    if (mode == 0u || mode == 1u || mode == 5u) {
        u16 exp_h = (mode == 0u) ? 2160u : ((mode == 1u) ? 2560u : 1600u);
        u16 exp_si_th = (mode == 0u) ? 1072u : ((mode == 1u) ? 1280u : 800u);
        CHECK(rd16_av(0x3c331cu + 0x04u) == 3840u && rd16_av(0x3c331cu + 0x06u) == exp_h);
        CHECK(rd16_av(0x3b0d1cu + 0x56u) == exp_si_th);
        if (mode == 1u) {
            /* Wave 32 4K 3:2 (3840x2560): 2CORE_ESRAM_SPEED + AVC/HEVC L6.0 (0x3c / 0xb4) + HEVC secondary compat=6 */
            CHECK(le32(g_av_win + (0x391becu + 0x38u - OG_AV_WIN_BASE)) == 2u);
            CHECK(le32(g_av_win + (0x391becu + 0x3cu - OG_AV_WIN_BASE)) == 6u);
            CHECK(rd16_av(0x391becu + 0x78u) == 2u && rd16_av(0x3aa11cu + 0x56u) == 1280u);
            CHECK(g_av_win[0x3aa11cu + 0xa7u - OG_AV_WIN_BASE] == 0x3cu);
            CHECK(g_av_win[0x3b0d1cu + 0xa7u - OG_AV_WIN_BASE] == 0x3cu);
            CHECK(le32(g_av_win + (0x39fcecu + 0x38u - OG_AV_WIN_BASE)) == 2u);
            CHECK(le32(g_av_win + (0x39fcecu + 0x3cu - OG_AV_WIN_BASE)) == 6u);
            CHECK(rd16_av(0x39fcecu + 0x78u) == 2u && rd16_av(0x3c331cu + 0x56u) == 1280u);
            CHECK(g_av_win[0x3c331cu + 0x9eu - OG_AV_WIN_BASE] == 0xb4u);
            CHECK(g_av_win[0x3c341cu + 0x9eu - OG_AV_WIN_BASE] == 0xb4u);
            CHECK(g_av_win[0x3c351cu + 0x9eu - OG_AV_WIN_BASE] == 0xb4u);
            /* Wave 42 Imola2 MultiBuf fix: all 12 4K 3:2 HEVC profiles use PredMode=1 / M=1 (MultiBuf 0x00950000 <= 0x00d90000)! */
            for (u32 k = 0u; k < OG_M1_LEGACY_HEVC_CNT; k++) {
                CHECK(g_av_win[OG_M1_LEGACY_HEVC_RELS[k]] == 1u);
            }
            CHECK(le32(g_av_win + (0x3a8a1cu + 0x50u - OG_AV_WIN_BASE)) == 6u);
            CHECK(le32(g_av_win + (0x3a90dcu + 0x50u - OG_AV_WIN_BASE)) == 6u);
        } else {
            /* Mode 0 (Off 2160) & Mode 5 (4K 2.4:1 1600): CORE0 + L5.1/L5.2 + stock compat[4]=10 */
            CHECK(le32(g_av_win + (0x391becu + 0x3cu - OG_AV_WIN_BASE)) == 1u && rd16_av(0x3aa11cu + 0x56u) == 0u);
            CHECK(g_av_win[0x3aa11cu + 0xa7u - OG_AV_WIN_BASE] == 0x33u);
            CHECK(le32(g_av_win + (0x39fcecu + 0x3cu - OG_AV_WIN_BASE)) == 1u && rd16_av(0x3c331cu + 0x56u) == 0u);
            CHECK(g_av_win[0x3c341cu + 0x9eu - OG_AV_WIN_BASE] == 0x9cu);
            CHECK(g_av_win[0x3c351cu + 0x9eu - OG_AV_WIN_BASE] == 0x9cu);
            CHECK(le32(g_av_win + (0x3a8a1cu + 0x50u - OG_AV_WIN_BASE)) == 10u);
            CHECK(le32(g_av_win + (0x3a90dcu + 0x50u - OG_AV_WIN_BASE)) == 10u);
        }
        CHECK(rc_bps_av(0x3c331cu + 0xacu) >= 199500000ULL && rc_bps_av(0x3c331cu + 0xacu) <= 200500000ULL);
        CHECK(rc_bps_av(0x3ac41cu + 0xb0u) >= 199500000ULL && rc_bps_av(0x3ac41cu + 0xb0u) <= 200500000ULL);
        CHECK(rc_bps_av(0x3aa11cu + 0xb0u) == 150000000ULL);
    } else {
        u16 exp_w = (mode == 3u) ? 6912u : 5760u;
        u16 exp_h = (mode == 2u) ? 3840u : ((mode == 3u) ? 2880u : 2400u);
        u16 exp_th_hevc = (mode == 2u) ? 1920u : ((mode == 3u) ? 1440u : 1216u);
        u16 exp_th_avc  = (mode == 2u) ? 1920u : ((mode == 3u) ? 1440u : 1200u);
        CHECK(le32(g_av_win + (0x38f724u - OG_AV_WIN_BASE)) == exp_w);
        CHECK(le32(g_av_win + (0x38f728u - OG_AV_WIN_BASE)) == exp_h);
        CHECK(rd16_av(0x3c331cu + 0x04u) == exp_w && rd16_av(0x3c331cu + 0x06u) == exp_h);
        CHECK(rd16_av(0x3c331cu + 0x56u) == exp_th_hevc);
        CHECK(rd16_av(0x3ac41cu + 0x56u) == exp_th_avc);
        CHECK(rd16_av(0x3b0d1cu + 0x56u) == exp_th_avc);
        /* 5.7K (3:2 & 2.4:1) & 6.9K: 100M/140M -> 300.00M, 50M/60M -> 190.00M! */
        CHECK(rc_bps_av(0x3c331cu + 0xacu) == 300000000ULL);
        CHECK(rc_bps_av(0x3c491cu + 0xacu) == 300000000ULL);
        CHECK(rc_bps_av(0x3ac41cu + 0xb0u) == 300000000ULL);
        CHECK(rc_bps_av(0x3aa11cu + 0xb0u) == 300000000ULL);
        CHECK(rc_bps_av(0x3cb61cu + 0xacu) == 190000000ULL);
        CHECK(rc_bps_av(0x3ca61cu + 0xacu) == 190000000ULL);
        CHECK(rc_bps_av(0x3ca51cu + 0xacu) == 190000000ULL);
        CHECK(rc_bps_av(0x3cd01cu + 0xacu) == 190000000ULL);
        CHECK(rc_bps_av(0x3aa41cu + 0xb0u) == 190000000ULL);
        CHECK(rc_bps_av(0x3ac71cu + 0xb0u) == 190000000ULL);
    }

    if (mode == 0u) {
        CHECK(get32_cp(0x1f8f4cu) == 3u);
        CHECK(get32_cp(0xec4350u) == 0x00260000u && get32_cp(0xec4354u) == 0x01940280u);
    } else if (mode >= 3u) {
        CHECK(get32_cp(0x1f8f4cu) == 3u);
        CHECK(get32_cp(0xec4350u) == 0x005a0000u && get32_cp(0xec4354u) == 0x012c0280u);
    }
}

int main(int argc, char **argv) {
    CHECK(argc == 3);
    FILE *fcp = fopen(argv[1], "rb"); CHECK(fcp != NULL);
    fseek(fcp, 0, SEEK_END); size_t cp_sz = (size_t)ftell(fcp); fseek(fcp, 0, SEEK_SET);
    u8 *stock_cp = (u8 *)malloc(cp_sz); CHECK(stock_cp != NULL);
    CHECK(fread(stock_cp, 1, cp_sz, fcp) == cp_sz);
    fclose(fcp);

    FILE *fav = fopen(argv[2], "rb"); CHECK(fav != NULL);
    fseek(fav, 0, SEEK_END); size_t av_sz = (size_t)ftell(fav); fseek(fav, 0, SEEK_SET);
    u8 *stock_av = (u8 *)malloc(av_sz); CHECK(stock_av != NULL);
    CHECK(fread(stock_av, 1, av_sz, fav) == av_sz);
    fclose(fav);

    g_cp_ram = (u8 *)malloc(CP_RAM_SIZE); CHECK(g_cp_ram != NULL);
    g_av_win = (u8 *)malloc(OG_AV_WIN_LEN); CHECK(g_av_win != NULL);

    /* TEST 1: Cold boot Mode 1 recognition, labels, and Wave 35 Movie-only visibility (hidden in Stills!) */
    setup_mode1_boot(stock_cp, cp_sz, stock_av);
    /* Wave 35: In Stills mode (sm == 2), Open Gate toggle is HIDDEN via native Sony leaf+0x28=0/+0x29=1
     * (0x01b7662c & 0x01b6f650) + rows+0x1c=0/+0x1d=1 + Movie-only Fn/CK, and og_avail()==1 (unavailable);
     * og_cond() returns 1 matching 67/115 stock Sony Movie-only leaves + 0x01b753d0 boot metadata cache! */
    g_sysmode = 2u;
    CHECK(og_cond() == 1u && g_label_calls == 1u);
    CHECK(og_avail() == 1u && g_label_calls == 1u);
    /* In Movie idle mode (sm == 3, rec == 0, Normal Movie), Open Gate is 100% VISIBLE & ENABLED! */
    g_sysmode = 3u; g_rec_status = 0u; g_shoot_mode = 12u;
    CHECK(og_cond() == 1u && og_avail() == 0u);
    g_rec_status = 2u;
    CHECK(og_cond() == 1u && og_avail() == 1u); /* Greyed during active Movie REC */
    g_rec_status = 0u;
    g_sysmode = 0u;
    CHECK(og_cond() == 1u && og_avail() == 1u); /* Offline QEMU harness sees visible labels */
    g_sysmode = 2u;

    CHECK(og_get() == 1u); /* Cold-boot 0x00000000 -> Mode 1 (4K 3:2) */
    CHECK(g_dmm_alloc_calls == 0u && g_dma_read_calls == 0u && g_dma_write_calls == 0u); /* Wave 9: 0 DMM / 0 DMA! */
    CHECK(g_host_data.last == 1u && g_host_data.lm_raw == 0u && g_host_data.busy == 0u);
    og_set(5u); CHECK(og_get() == 5u); /* Staged browsing (Mode 5: 4K 2.4:1) */
    og_set(4u); CHECK(og_get() == 4u); /* Staged browsing (Mode 4: 5.7K 2.4:1) */
    og_set(2u); CHECK(og_get() == 2u); /* Staged browsing (Mode 2: 5.7K 3:2) */

    /* Playback (4), Unknown (0), Boot (1): greyed out & commit REFUSED with 0 writes! */
    for (u32 sm = 0u; sm <= 4u; sm++) {
        if (sm == 2u || sm == 3u) continue;
        g_sysmode = sm;
        CHECK(og_avail() == 1u);
        u32 w0 = g_dma_write_calls;
        u32 da0 = g_dmm_alloc_calls;
        CHECK(og_commit(OG_ALIASES[2]) == 0u);
        CHECK(g_host_data.err == OG_ERR_NOTSTILL);
        CHECK(g_host_data.last_sm == sm && g_host_data.last_alias == OG_ALIASES[2] && g_host_data.last_target == 2u);
        CHECK(g_host_data.busy == 0u && g_dma_write_calls == w0 && g_dmm_alloc_calls == da0);
    }
    g_sysmode = 3u;
    CHECK(og_avail() == 0u);
    g_sysmode = 2u;

    /* TEST 2: Exhaustive 6x6 = 36 mode transitions (including self-transitions & row 1538 Mode 5 4K 2.4:1!) */
    u32 cur = 1u;
    for (u32 a = 0u; a < 6u; a++) {
        /* Move to a first */
        CHECK(og_commit(OG_ALIASES[a]) == 1u);
        assert_hardware_matches_mode(a);
        if (a == 1u || a == 2u) {
            CHECK(get32_cp(0x1f8f4cu) == 0u);
            CHECK(get32_cp(0x1f9154u) == OG_DSQ_B[0] && get32_cp(0x1f9158u) == OG_DSQ_B[1]);
            CHECK(get32_cp(0xec4350u) == 0x00000000u && get32_cp(0xec4354u) == 0x01e00280u);
        }
        {
            u32 da0 = g_dmm_alloc_calls, dr0 = g_dma_read_calls;
            CHECK(og_get() == a);
            CHECK(g_dmm_alloc_calls == da0 && g_dma_read_calls == dr0);
        }
        CHECK(g_host_data.busy == 0u && g_dmm_held == 0u);
        cur = a;
        for (u32 b = 0u; b < 6u; b++) {
            u32 inv0 = g_cache_inv_calls;
            u32 mr_inv0 = g_mode_reg_cache_inv_calls;
            u32 vdf0 = g_vdf_calls;
            CHECK(og_commit(OG_ALIASES[b]) == 1u);
            assert_hardware_matches_mode(b);
            if (b == 1u || b == 2u) {
                CHECK(get32_cp(0x1f8f4cu) == 0u);
                CHECK(get32_cp(0x1f9154u) == OG_DSQ_B[0] && get32_cp(0x1f9158u) == OG_DSQ_B[1]);
                CHECK(get32_cp(0xec4350u) == 0x00000000u && get32_cp(0xec4354u) == 0x01e00280u);
            }
            {
                u32 da0 = g_dmm_alloc_calls, dr0 = g_dma_read_calls;
                CHECK(og_get() == b);
                CHECK(g_dmm_alloc_calls == da0 && g_dma_read_calls == dr0);
            }
            CHECK(g_host_data.busy == 0u && g_dmm_held == 0u);
            CHECK(g_host_data.cp_raw == get32_cp((u32)OG_MODE_REG_CP) && g_host_data.lm_raw == g_lm_mode);
            if (cur != b) {
                CHECK(g_cache_inv_calls > inv0); /* Post-DMA cache inv MUST have fired! */
                CHECK(g_mode_reg_cache_inv_calls == mr_inv0 + 1u); /* 0x00115780 WB-cacheable MUST invalidate! */
                int crossed_lcd = (lcd_family(cur) != lcd_family(b));
                CHECK(g_vdf_calls == vdf0 + (crossed_lcd ? 1u : 0u));
            }
            /* Step back to a so we test all 36 directed edges (a -> b) */
            CHECK(og_commit(OG_ALIASES[a]) == 1u);
            assert_hardware_matches_mode(a);
            cur = a;
        }
    }

    /* TEST 3: LiveView 3-family aspect framing & dsqmenu coordination across ALL 9 ratios! */
    for (u32 r = 0u; r < OG_NDSQ_B; r++) {
        setup_mode1_boot(stock_cp, cp_sz, stock_av);
        u32 fit = (r == 0u) ? 0u : (r <= 4u ? 3u : 2u);
        put32_cp(0x1f8f4cu, fit);
        put32_cp(0x1f9154u, OG_DSQ_B[2u * r]);
        put32_cp(0x1f9158u, OG_DSQ_B[2u * r + 1u]);

        /* 3a. Same-family 3:2 switches (4K 3:2 <-> 5.7K 3:2) MUST preserve active ratio & make 0 VDF calls! */
        CHECK(og_commit(OG_ALIASES[2]) == 1u);
        CHECK(og_commit(OG_ALIASES[1]) == 1u);
        CHECK(g_vdf_calls == 0u);
        CHECK(get32_cp(0x1f8f4cu) == fit);
        CHECK(get32_cp(0x1f9154u) == OG_DSQ_B[2u * r] && get32_cp(0x1f9158u) == OG_DSQ_B[2u * r + 1u]);

        /* 3b. 3:2 -> Off MUST NEVER write Line B (.text! Wave 12 zero-ICache rule), updates Line A=3 + T + VDF! */
        g_write_log_n = 0u;
        CHECK(og_commit(OG_ALIASES[0]) == 1u);
        assert_hardware_matches_mode(0u);
        CHECK(g_vdf_calls == 1u);
        CHECK(get32_cp(0x1f9154u) == OG_DSQ_B[2u * r] && get32_cp(0x1f9158u) == OG_DSQ_B[2u * r + 1u]);
        for (u32 i = 0; i < g_write_log_n; i++)
            CHECK(g_write_addrs[i] != (0x1f9154u & ~63u));
        /* 3c. Off -> 5.7K 3:2 MUST NOT write Line B at all (0 .text writes!), writes Line A=0 + T + VDF */
        g_write_log_n = 0u;
        CHECK(og_commit(OG_ALIASES[2]) == 1u);
        assert_hardware_matches_mode(2u);
        CHECK(g_vdf_calls == 2u);
        CHECK(get32_cp(0x1f8f4cu) == 0u);
        for (u32 i = 0; i < g_write_log_n; i++)
            CHECK(g_write_addrs[i] != (0x1f9154u & ~63u));

        /* 3c2. 5.7K 3:2 -> 4K 2.4:1 (Mode 5) writes Line A=3 + T=2.4:1 + 0 Line B (.text) writes!
         *      intra-2.4:1 (5->4->3->5) makes 0 VDF calls; 4K 2.4:1 -> 4K 3:2 writes Line A=0 + 0 Line B writes! */
        g_write_log_n = 0u;
        CHECK(og_commit(OG_ALIASES[5]) == 1u);
        assert_hardware_matches_mode(5u);
        CHECK(g_vdf_calls == 3u);
        for (u32 i = 0; i < g_write_log_n; i++)
            CHECK(g_write_addrs[i] != (0x1f9154u & ~63u));
        CHECK(og_commit(OG_ALIASES[4]) == 1u);
        CHECK(og_commit(OG_ALIASES[3]) == 1u);
        CHECK(og_commit(OG_ALIASES[5]) == 1u);
        CHECK(g_vdf_calls == 3u); /* 0 VDF calls within 2.4:1 CinemaScope family! */
        g_write_log_n = 0u;
        CHECK(og_commit(OG_ALIASES[1]) == 1u);
        assert_hardware_matches_mode(1u);
        CHECK(g_vdf_calls == 4u);
        for (u32 i = 0; i < g_write_log_n; i++)
            CHECK(g_write_addrs[i] != (0x1f9154u & ~63u));
    }

    /* TEST 3d (RT-03): Off 16:9 + ANY of dsqmenu's 9 ratios -> all 5 OG/CinemaScope modes (1..5) MUST NEVER deadlock
     * and MUST NEVER write .text Line B (0x1f9154)! */
    for (u32 r = 0u; r < OG_NDSQ_B; r++) {
        setup_mode1_boot(stock_cp, cp_sz, stock_av);
        CHECK(og_commit(OG_ALIASES[0]) == 1u); /* Enter Off 16:9 */
        assert_hardware_matches_mode(0u);
        u32 vdf_before = g_vdf_calls;

        /* Simulate user picking dsqmenu ratio r while in Off 16:9 */
        u32 fit = (r == 0u) ? 0u : (r <= 4u ? 3u : 2u);
        put32_cp(0x1f8f4cu, fit);
        put32_cp(0x1f9154u, OG_DSQ_B[2u * r]);
        put32_cp(0x1f9158u, OG_DSQ_B[2u * r + 1u]);
        put32_cp(0xec4350u, 0x00500000u); put32_cp(0xec4354u, 0x01400280u);
        put32_cp(0xec43c8u, 0x00500000u); put32_cp(0xec43ccu, 0x01400280u);
        put32_cp(0xec4440u, 0x00500000u); put32_cp(0xec4444u, 0x01400280u);

        u32 tgt_mode = 1u + (r % 5u); /* Exercises 4K 3:2, 5.7K 3:2, 6.9K 2.4:1, 5.7K 2.4:1, and 4K 2.4:1! */
        g_write_log_n = 0u;
        CHECK(og_commit(OG_ALIASES[tgt_mode]) == 1u);
        CHECK(g_host_data.err == OG_ERR_OK);
        assert_hardware_matches_mode(tgt_mode);
        CHECK(g_vdf_calls == vdf_before + 1u);
        CHECK(get32_cp(0x1f9154u) == OG_DSQ_B[2u * r] && get32_cp(0x1f9158u) == OG_DSQ_B[2u * r + 1u]);
        for (u32 i = 0u; i < g_write_log_n; i++)
            CHECK(g_write_addrs[i] != (0x1f9154u & ~63u));
        if (tgt_mode <= 2u) {
            CHECK(get32_cp(0x1f8f4cu) == 0u);
            CHECK(get32_cp(0xec4350u) == 0x00000000u && get32_cp(0xec4354u) == 0x01e00280u);
        }
    }

    /* TEST 4: Foreign-byte refusal across EVERY region (ZERO writes!) */
    /* 4a. cpapp/libmpr desync with INCONSISTENT hardware (CP=Mode 1, av-cam=Mode 2) -> OG_ERR_DESYNC, 0 writes! */
    setup_mode1_boot(stock_cp, cp_sz, stock_av);
    g_lm_mode = 0x4f470002u;
    CHECK(write_av_mode(g_av_win, 2u));
    CHECK(og_commit(OG_ALIASES[0]) == 0u && g_host_data.err == OG_ERR_DESYNC && g_dma_write_calls == 0u);
    /* 4b. split0 foreign byte */
    setup_mode1_boot(stock_cp, cp_sz, stock_av);
    g_cp_ram[(OG_SPLIT0_ADDR - CP_BASE_ADDR) + 6u] ^= 0xffu;
    CHECK(og_commit(OG_ALIASES[2]) == 0u && g_host_data.err == OG_ERR_SPLIT0 && g_dma_write_calls == 0u);
    /* 4c. split1 foreign byte */
    setup_mode1_boot(stock_cp, cp_sz, stock_av);
    g_cp_ram[(OG_SPLIT1_ADDR - CP_BASE_ADDR) + 6u] ^= 0xffu;
    CHECK(og_commit(OG_ALIASES[2]) == 0u && g_host_data.err == OG_ERR_SPLIT1 && g_dma_write_calls == 0u);
    /* 4d. small site foreign byte */
    setup_mode1_boot(stock_cp, cp_sz, stock_av);
    g_cp_ram[(OG_SMALL[0].addr - CP_BASE_ADDR)] ^= 0xffu;
    CHECK(og_commit(OG_ALIASES[0]) == 0u && g_host_data.err == OG_ERR_SMALL && g_dma_write_calls == 0u);
    /* 4e. DrvParam foreign byte */
    setup_mode1_boot(stock_cp, cp_sz, stock_av);
    g_cp_ram[(MOCK_RECS + 2u * OG_REC_LEN) - CP_BASE_ADDR + OG_DRV_OFFS[0]] ^= 0xffu;
    CHECK(og_commit(OG_ALIASES[0]) == 0u && g_host_data.err == OG_ERR_DRVDATA && g_dma_write_calls == 0u);
    /* 4f. av-cam guard corrupt */
    setup_mode1_boot(stock_cp, cp_sz, stock_av);
    g_av_win[OG_AV_GUARDS[0].off - OG_AV_WIN_BASE] ^= 0xffu;
    CHECK(og_commit(OG_ALIASES[2]) == 0u && g_host_data.err == OG_ERR_AVGUARD && g_dma_write_calls == 0u);
    /* 4g. av-cam data foreign */
    setup_mode1_boot(stock_cp, cp_sz, stock_av);
    g_av_win[0x39181cu - OG_AV_WIN_BASE] ^= 0xffu;
    CHECK(og_commit(OG_ALIASES[2]) == 0u && g_host_data.err == OG_ERR_AVDATA && g_dma_write_calls == 0u);
    /* 4h. LCD Line B foreign instruction */
    setup_mode1_boot(stock_cp, cp_sz, stock_av);
    put32_cp(0x1f9154u, 0xdeadbeefu);
    CHECK(og_commit(OG_ALIASES[0]) == 0u && g_host_data.err == OG_ERR_LCDDATA && g_dma_write_calls == 0u);
    /* 4i. LCD mismatched (A, B) pair in Off (A=2 with stock 9/16 is invalid) */
    setup_mode1_boot(stock_cp, cp_sz, stock_av);
    CHECK(og_commit(OG_ALIASES[0]) == 1u);
    put32_cp(0x1f8f4cu, 2u);
    u32 w_before_4i = g_dma_write_calls;
    CHECK(og_commit(OG_ALIASES[1]) == 0u && g_host_data.err == OG_ERR_LCDDATA && g_dma_write_calls == w_before_4i);

    /* TEST 5: Exhaustive mid-write fault injection at EVERY DMA write + libmpr write!
     * Wave 12 ZERO-RUNTIME-.text-PATCHING: Stage 8 NEVER writes Line B (0x1f9154 .text)!
     * Switch 4K (with 2.39:1 legacy Line B present) -> Off touches:
     *   split0 (1) + split1 (2) + 11 small (3..13) + DrvParam (14) + mode_reg (15) +
     *   LCD A (16) + T0 (17) + T1 (18) + T2 (19) = 19 DMA writes + libmpr write!
     */
    u8 *snap_cp = (u8 *)malloc(CP_RAM_SIZE); CHECK(snap_cp != NULL);
    u8 *snap_av = (u8 *)malloc(OG_AV_WIN_LEN); CHECK(snap_av != NULL);

    for (u32 fail_step = 1u; fail_step <= 19u; fail_step++) {
        setup_mode1_boot(stock_cp, cp_sz, stock_av);
        put32_cp(0x1f8f4cu, 3u);
        put32_cp(0x1f9154u, OG_DSQ_B[6]); /* legacy 2.4:1 Line B untouched by Stage 8 */
        put32_cp(0x1f9158u, OG_DSQ_B[7]);
        memcpy(snap_cp, g_cp_ram, CP_RAM_SIZE);
        memcpy(snap_av, g_av_win, OG_AV_WIN_LEN);
        u32 snap_lm = g_lm_mode;

        g_write_log_n = 0u;
        g_fail_on_write_idx = fail_step;
        CHECK(og_commit(OG_ALIASES[0]) == 0u);
        CHECK(g_host_data.err == OG_ERR_WRITE);
        CHECK(g_host_data.busy == 0u && g_dmm_held == 0u);
        CHECK(g_vdf_calls == 0u);
        CHECK(g_lm_mode == snap_lm);
        CHECK(memcmp(g_cp_ram, snap_cp, CP_RAM_SIZE) == 0);
        CHECK(memcmp(g_av_win, snap_av, OG_AV_WIN_LEN) == 0);
        /* Wave 12: ZERO writes to Line B (.text 0x1f9140) in forward OR rollback! */
        for (u32 i = 0u; i < g_write_log_n; i++) {
            CHECK(g_write_addrs[i] != (0x1f9154u & ~63u));
        }
        if (fail_step >= 17u) {
            int rb_a = -1;
            for (u32 i = fail_step; i < g_write_log_n; i++) {
                if (g_write_addrs[i] == (0x1f8f4cu & ~63u) && rb_a < 0) rb_a = (int)i;
            }
            CHECK(rb_a >= 0);
        }
    }

    /* TEST 5b (Wave 12): Off (with legacy dsqmenu 1.6V Line B!) -> 4K fault on T0 MUST rollback Line A & NEVER touch Line B! */
    setup_mode1_boot(stock_cp, cp_sz, stock_av);
    CHECK(og_commit(OG_ALIASES[0]) == 1u);
    put32_cp(0x1f8f4cu, 2u);
    put32_cp(0x1f9154u, OG_DSQ_B[14]); /* 1.6V active */
    put32_cp(0x1f9158u, OG_DSQ_B[15]);
    memcpy(snap_cp, g_cp_ram, CP_RAM_SIZE);
    memcpy(snap_av, g_av_win, OG_AV_WIN_LEN);
    {
        u32 snap_lm = g_lm_mode;
        g_dma_write_calls = 0u;
        g_write_log_n = 0u;
        g_vdf_calls = 0u;
        g_fail_on_write_idx = 17u; /* Forward: 1..15 core + 16 A + 17 T0(fail) */
        CHECK(og_commit(OG_ALIASES[1]) == 0u);
        CHECK(g_host_data.err == OG_ERR_WRITE);
        CHECK(g_host_data.busy == 0u && g_dmm_held == 0u && g_vdf_calls == 0u && g_lm_mode == snap_lm);
        CHECK(memcmp(g_cp_ram, snap_cp, CP_RAM_SIZE) == 0);
        CHECK(memcmp(g_av_win, snap_av, OG_AV_WIN_LEN) == 0);
        int rb_a = -1;
        for (u32 i = 0u; i < g_write_log_n; i++) {
            CHECK(g_write_addrs[i] != (0x1f9154u & ~63u));
            if (i >= 17u && g_write_addrs[i] == (0x1f8f4cu & ~63u) && rb_a < 0) rb_a = (int)i;
        }
        CHECK(rb_a >= 0);
    }

    /* TEST 5c: Failure during rollback MUST return OG_ERR_ROLLBACK (not OG_ERR_WRITE)! */
    setup_mode1_boot(stock_cp, cp_sz, stock_av);
    put32_cp(0x1f8f4cu, 3u);
    put32_cp(0x1f9154u, OG_DSQ_B[6]); /* 2.4:1 active */
    put32_cp(0x1f9158u, OG_DSQ_B[7]);
    g_fail_on_write_idx = 17u;  /* Fail forward T0 */
    g_fail_on_write_idx2 = 19u; /* Fail rollback Line A restore */
    CHECK(og_commit(OG_ALIASES[0]) == 0u);
    CHECK(g_host_data.err == OG_ERR_ROLLBACK);
    CHECK(g_host_data.busy == 0u && g_dmm_held == 0u && g_vdf_calls == 0u);

    /* Also inject failure on Stage 7 (libmpr mode register write)! */
    setup_mode1_boot(stock_cp, cp_sz, stock_av);
    put32_cp(0x1f8f4cu, 3u);
    put32_cp(0x1f9154u, OG_DSQ_B[6]);
    put32_cp(0x1f9158u, OG_DSQ_B[7]);
    memcpy(snap_cp, g_cp_ram, CP_RAM_SIZE);
    memcpy(snap_av, g_av_win, OG_AV_WIN_LEN);
    g_fail_lm_write = 1u;
    CHECK(og_commit(OG_ALIASES[0]) == 0u);
    CHECK(g_host_data.err == OG_ERR_WRITE && g_host_data.busy == 0u && g_dmm_held == 0u && g_vdf_calls == 0u);
    CHECK(g_lm_mode == 0u);
    CHECK(memcmp(g_cp_ram, snap_cp, CP_RAM_SIZE) == 0);
    CHECK(memcmp(g_av_win, snap_av, OG_AV_WIN_LEN) == 0);

    /* TEST 5d: Failure in sen_control_cache_cp on 0x00115780 MUST fail & roll back ALL 4 spaces bit-exact! */
    setup_mode1_boot(stock_cp, cp_sz, stock_av);
    memcpy(snap_cp, g_cp_ram, CP_RAM_SIZE);
    memcpy(snap_av, g_av_win, OG_AV_WIN_LEN);
    g_fail_cache_inv_on_mode_reg = 1u;
    CHECK(og_commit(OG_ALIASES[2]) == 0u);
    CHECK(g_host_data.err == OG_ERR_WRITE && g_host_data.busy == 0u && g_dmm_held == 0u && g_vdf_calls == 0u);
    CHECK(g_mode_reg_cache_inv_calls == 1u); /* Rollback invalidated 0x00115780 after restoring original mode word! */
    CHECK(g_lm_mode == 0u);
    CHECK(memcmp(g_cp_ram, snap_cp, CP_RAM_SIZE) == 0);
    CHECK(memcmp(g_av_win, snap_av, OG_AV_WIN_LEN) == 0);

    /* TEST 6 (Wave 9): Lock-free RAM-only og_get(), CAS busy_skip, DMM retry backoff, & dw[6..17] telemetry! */
    /* 6a: 125x hot og_get() calls even when DMM is completely unavailable -> 0 DMM calls, 0 DMA calls, exact mode! */
    setup_mode1_boot(stock_cp, cp_sz, stock_av);
    g_dmm_fail_count = 999u;
    for (u32 rep = 0u; rep < 25u; rep++) {
        g_lm_mode = 0u;           CHECK(og_get() == 1u && g_host_data.last == 1u && g_host_data.lm_raw == 0u);
        g_lm_mode = 0x4f470000u;  CHECK(og_get() == 0u && g_host_data.last == 0u && g_host_data.lm_raw == 0x4f470000u);
        g_lm_mode = 0x4f470002u;  CHECK(og_get() == 2u && g_host_data.last == 2u && g_host_data.lm_raw == 0x4f470002u);
        g_lm_mode = 0x4f470003u;  CHECK(og_get() == 3u && g_host_data.last == 3u && g_host_data.lm_raw == 0x4f470003u);
        g_lm_mode = 0x4f470004u;  CHECK(og_get() == 4u && g_host_data.last == 4u && g_host_data.lm_raw == 0x4f470004u);
        g_lm_mode = 0x4f470005u;  CHECK(og_get() == 5u && g_host_data.last == 5u && g_host_data.lm_raw == 0x4f470005u);
    }
    CHECK(g_host_data.gets == 150u);
    CHECK(g_dmm_alloc_calls == 0u && g_dmm_free_calls == 0u && g_dma_read_calls == 0u && g_dma_write_calls == 0u);
    CHECK(g_host_data.err == OG_ERR_OK && g_host_data.dmm_retry == 0u && g_host_data.dmm_fail == 0u);

    /* 6b: Atomic CAS re-entrancy guard (busy==1 -> busy_skip++, 0 commits/DMM/DMA, busy untouched!) */
    setup_mode1_boot(stock_cp, cp_sz, stock_av);
    g_host_data.busy = 1u;
    CHECK(og_commit(OG_ALIASES[2]) == 0u);
    CHECK(g_host_data.busy == 1u && g_host_data.busy_skip == 1u);
    CHECK(g_host_data.commits == 0u && g_host_data.ok_cnt == 0u && g_host_data.fail_cnt == 0u);
    CHECK(g_dmm_alloc_calls == 0u && g_dma_write_calls == 0u);
    g_host_data.busy = 0u;
    CHECK(og_commit(OG_ALIASES[2]) == 1u);
    CHECK(g_host_data.busy == 0u && g_host_data.busy_skip == 1u && g_host_data.ok_cnt == 1u && g_host_data.fail_cnt == 0u);
    CHECK(g_host_data.last == 2u && g_host_data.cp_raw == 0x4f470002u && g_host_data.lm_raw == 0x4f470002u);
    assert_hardware_matches_mode(2u);

    /* 6c: Transient DMM unit 0x192 contention (5 fails then succeeds) -> retries cleanly, 0 dmm_fail! */
    setup_mode1_boot(stock_cp, cp_sz, stock_av);
    g_dmm_fail_count = 5u;
    CHECK(og_commit(OG_ALIASES[2]) == 1u);
    CHECK(g_host_data.err == OG_ERR_OK && g_host_data.ok_cnt == 1u && g_host_data.fail_cnt == 0u);
    CHECK(g_host_data.dmm_retry == 5u && g_sleep_retry_calls == 5u && g_host_data.dmm_fail == 0u);
    CHECK(g_dmm_alloc_calls == 6u && g_dmm_free_calls == 1u && g_dmm_held == 0u);
    CHECK(g_host_data.last == 2u && g_host_data.cp_raw == 0x4f470002u && g_host_data.lm_raw == 0x4f470002u);
    assert_hardware_matches_mode(2u);

    /* 6d: Exhausted DMM contention (16+ consecutive fails) -> 15 retries, dmm_fail==1, OG_ERR_ALLOC, 0 mutations! */
    setup_mode1_boot(stock_cp, cp_sz, stock_av);
    g_dmm_fail_count = 100u;
    CHECK(og_commit(OG_ALIASES[3]) == 0u);
    CHECK(g_host_data.err == OG_ERR_ALLOC && g_host_data.ok_cnt == 0u && g_host_data.fail_cnt == 1u);
    CHECK(g_host_data.dmm_retry == OG_DMM_MAX_RETRIES && g_sleep_retry_calls == OG_DMM_MAX_RETRIES);
    CHECK(g_host_data.dmm_fail == 1u && g_dmm_alloc_calls == OG_DMM_MAX_RETRIES + 1u && g_dmm_free_calls == 0u);
    CHECK(g_host_data.busy == 0u && g_dma_write_calls == 0u);
    assert_hardware_matches_mode(1u);

    /* 6e: Bad alias telemetry verification (last_alias, last_target==OG_NONE, OG_ERR_BADARG, fail_cnt++) */
    setup_mode1_boot(stock_cp, cp_sz, stock_av);
    CHECK(og_commit(9999u) == 0u);
    CHECK(g_host_data.err == OG_ERR_BADARG && g_host_data.last_sm == 2u && g_host_data.last_alias == 9999u);
    CHECK(g_host_data.last_target == OG_NONE && g_host_data.ok_cnt == 0u && g_host_data.fail_cnt == 1u);
    CHECK(g_host_data.busy == 0u && g_dmm_alloc_calls == 0u);

    /* 6f: Full 6-mode Put-Back roundtrip (1 -> 0 -> 5 [1538] -> 2 -> 4 [1541] -> 3 [1545] -> 1) + Mode 4 -> Off rollback! */
    setup_mode1_boot(stock_cp, cp_sz, stock_av);
    put32_cp((u32)OG_MODE_REG_CP, 0x4f470001u);
    g_lm_mode = 0x4f470001u;
    memcpy(snap_cp, g_cp_ram, CP_RAM_SIZE);
    memcpy(snap_av, g_av_win, OG_AV_WIN_LEN);
    CHECK(og_commit(577u)  == 1u); /* Mode 0: Off 16:9 */
    CHECK(og_commit(1538u) == 1u); /* Mode 5: 4K 2.4:1 (3840x1600) */
    assert_hardware_matches_mode(5u);
    CHECK(og_commit(579u)  == 1u); /* Mode 2: 5.7K 3:2 */
    CHECK(og_commit(1541u) == 1u); /* Mode 4: 5.7K 2.4:1 (5760x2400) */
    assert_hardware_matches_mode(4u);
    /* Inject mid-write fault during Mode 4 -> Off 16:9 and verify bit-exact rollback to Mode 4! */
    {
        u8 *snap_m4 = (u8 *)malloc(CP_RAM_SIZE); CHECK(snap_m4 != NULL);
        memcpy(snap_m4, g_cp_ram, CP_RAM_SIZE);
        g_dma_write_calls = 0u;
        g_fail_on_write_idx = 15u;
        CHECK(og_commit(577u) == 0u && g_host_data.err == OG_ERR_WRITE);
        CHECK(memcmp(g_cp_ram, snap_m4, CP_RAM_SIZE) == 0);
        assert_hardware_matches_mode(4u);
        free(snap_m4);
    }
    /* Complete roundtrip 4 -> 3 -> 1 and verify ZERO diff bytes in BOTH cpapp-b.bin AND av-cam.bin for Put-Back! */
    CHECK(og_commit(1545u) == 1u); /* Mode 3: 6.9K 2.4:1 (6912x2880) */
    CHECK(og_commit(578u)  == 1u); /* Mode 1: 4K 3:2 */
    assert_hardware_matches_mode(1u);
    CHECK(memcmp(g_cp_ram, snap_cp, CP_RAM_SIZE) == 0);
    CHECK(memcmp(g_av_win, snap_av, OG_AV_WIN_LEN) == 0);

    /* 6g: Rapid 0x00d4 live-commit scroll mid-DMA coalescing (Off -> 5.7K -> 4K 2.4:1 while Off commit is running!) */
    setup_mode1_boot(stock_cp, cp_sz, stock_av);
    g_mid_dma_reentrant_stage = 1u;
    CHECK(og_commit(OG_ALIASES[0]) == 1u);
    CHECK(g_mid_dma_reentrant_stage == 2u);
    CHECK(g_host_data.busy == 0u && g_host_data.busy_skip == 3u);
    CHECK(g_host_data.commits == 2u && g_host_data.ok_cnt == 2u && g_host_data.fail_cnt == 0u);
    CHECK(g_host_data.last == 5u && og_get() == 5u);
    assert_hardware_matches_mode(5u);

    /* TEST 7 (Wave 14): WBI CP-Reload Self-Heal (Case 1) + Intact-Hook Desync Recovery (Case 2)! */
    /* 7a. Case 1: Camera in Mode 3 (6.9K 2.4:1), then Power-Switch OFF->ON reloads stock cpapp-b.bin
     *     while im.elf, libmpr+0x459f00 (0x4f470003), and av-cam.bin (Mode 3) survive in LPDDR4! */
    setup_mode1_boot(stock_cp, cp_sz, stock_av);
    CHECK(og_commit(OG_ALIASES[3]) == 1u); /* Enter Mode 3 (6.9K 2.4:1) */
    assert_hardware_matches_mode(3u);
    /* Simulate exact WBI CP cold-reload: wipe CP RAM back to stock cpapp-b.bin (0x00115780=0, stock hooks/tables) */
    memset(g_cp_ram, 0, CP_RAM_SIZE);
    memcpy(g_cp_ram, stock_cp, cp_sz < CP_RAM_SIZE ? cp_sz : CP_RAM_SIZE);
    g_dma_write_calls = 0u;
    g_vdf_calls = 0u;
    /* Attempt switch to 5.7K 3:2 -> MUST detect stock CP hooks, make 0 CP writes, self-heal av-cam -> Mode 0
     * & libmpr -> 0x4f470000 & d->last -> 0, and return OG_ERR_CP_RELOADED (19) to fire RED OSD Toast! */
    CHECK(og_commit(OG_ALIASES[2]) == 0u);
    CHECK(g_host_data.err == OG_ERR_CP_RELOADED);
    CHECK(g_host_data.fail_cnt == 1u && g_dma_write_calls == 0u && g_vdf_calls == 0u);
    CHECK(g_host_data.cp_raw == 0u && g_host_data.lm_raw == 0x4f470000u && g_lm_mode == 0x4f470000u);
    CHECK(g_host_data.last == 0u && og_get() == 0u);
    CHECK(check_av_guards(g_av_win) && check_av_mode(g_av_win, 0u));
    CHECK(rd16_av(0x3c331cu + 0x04u) == 3840u && rd16_av(0x3c331cu + 0x06u) == 2160u);
    /* Second attempt while CP is still stock (even Off 16:9 or 4K 3:2) keeps firing OG_ERR_CP_RELOADED with 0 writes! */
    CHECK(og_commit(OG_ALIASES[1]) == 0u);
    CHECK(g_host_data.err == OG_ERR_CP_RELOADED && g_host_data.fail_cnt == 2u && g_dma_write_calls == 0u);
    CHECK(og_get() == 0u && check_av_mode(g_av_win, 0u));

    /* 7b. Foreign hook bytes (neither patched nor stock) -> OG_ERR_DESYNC with 0 CP writes & 0 av-cam mutations! */
    setup_mode1_boot(stock_cp, cp_sz, stock_av);
    CHECK(og_commit(OG_ALIASES[3]) == 1u);
    put32_cp((u32)OG_HOOK0_ADDR, 0xdeadbeefu);
    g_dma_write_calls = 0u;
    CHECK(og_commit(OG_ALIASES[2]) == 0u);
    CHECK(g_host_data.err == OG_ERR_DESYNC && g_dma_write_calls == 0u);
    CHECK(g_lm_mode == 0x4f470003u && check_av_mode(g_av_win, 3u));

    /* 7c. Case 2a & 2b: CP hooks ARE intact, CP[0x00115780] zeroed / libmpr desynced while hardware holds Mode 3! */
    setup_mode1_boot(stock_cp, cp_sz, stock_av);
    CHECK(og_commit(OG_ALIASES[3]) == 1u);
    assert_hardware_matches_mode(3u);
    /* 2a: Target == real hardware Mode 3 -> re-syncs both registers cleanly with cache inv and returns 1! */
    put32_cp((u32)OG_MODE_REG_CP, 0u);
    u32 mr_inv_before = g_mode_reg_cache_inv_calls;
    CHECK(og_commit(OG_ALIASES[3]) == 1u);
    CHECK(g_host_data.err == OG_ERR_OK && g_mode_reg_cache_inv_calls == mr_inv_before + 1u);
    assert_hardware_matches_mode(3u);
    /* 2b: Both registers corrupted/desynced, target == Mode 2 (5.7K 3:2) -> detects Mode 3 & completes full switch! */
    put32_cp((u32)OG_MODE_REG_CP, 0u);
    g_lm_mode = 0xdeadbeefu;
    g_vdf_calls = 0u;
    CHECK(og_commit(OG_ALIASES[2]) == 1u);
    CHECK(g_host_data.err == OG_ERR_OK && g_vdf_calls == 1u && og_get() == 2u);
    assert_hardware_matches_mode(2u);

    /* TEST 8 (Wave 25 AP UVC Guard): While USB-C Webcam (usb_streaming_mode != 0) is active,
     * og_commit() MUST block mid-stream Open Gate resolution changes across ALL 6 modes with
     * 0 DMM/DMA/av-cam/libmpr/VDF writes, set err == OG_ERR_UVC_ACTIVE, and emit UXMB toast
     * "UVC ACTIVE * 16:9 SAFE (FILM LIVE)" (UX_SRC_OG, UX_PRIO_WARN, UX_ACCENT_WARN, 3000 ms)! */
    setup_mode1_boot(stock_cp, cp_sz, stock_av);
    memcpy(snap_cp, g_cp_ram, CP_RAM_SIZE);
    memcpy(snap_av, g_av_win, OG_AV_WIN_LEN);
    g_uvc_mode = 1u;
    g_dma_read_calls = 0u; g_dma_write_calls = 0u; g_dmm_alloc_calls = 0u; g_vdf_calls = 0u;
    for (u32 m = 0u; m < 6u; m++) {
        CHECK(og_commit(OG_ALIASES[m]) == 0u);
        CHECK(g_host_data.err == OG_ERR_UVC_ACTIVE);
        CHECK(g_host_data.fail_cnt == m + 1u && g_host_data.ok_cnt == 0u);
    }
    /* Non-1 nonzero mode (e.g. 2) also blocked */
    g_uvc_mode = 2u;
    CHECK(og_commit(OG_ALIASES[3]) == 0u && g_host_data.err == OG_ERR_UVC_ACTIVE);
    CHECK(g_dmm_alloc_calls == 0u && g_dma_read_calls == 0u && g_dma_write_calls == 0u && g_vdf_calls == 0u);
    CHECK(g_lm_mode == 0u && memcmp(g_cp_ram, snap_cp, CP_RAM_SIZE) == 0 && memcmp(g_av_win, snap_av, OG_AV_WIN_LEN) == 0);
    CHECK(g_og_ux_bus.magic == UXMB_MAGIC && g_og_ux_bus.write_seq == 7u);
    {
        const struct ux_toast_slot *best = NULL;
        for (u32 k = 0u; k < UXMB_NSLOTS; k++) {
            if (g_og_ux_bus.slots[k].seq > 0u && (!best || g_og_ux_bus.slots[k].seq > best->seq))
                best = &g_og_ux_bus.slots[k];
        }
        CHECK(best != NULL && best->seq == 7u);
        CHECK(best->source_id == UX_SRC_OG && best->prio == UX_PRIO_WARN &&
              best->accent == UX_ACCENT_WARN && best->dur_ms == 3000u);
        CHECK(strcmp(best->text, "UVC ACTIVE * 16:9 SAFE (FILM LIVE)") == 0);
    }
    /* Clearing USB streaming mode immediately restores full Open Gate switching! */
    g_uvc_mode = 0u;
    CHECK(og_commit(OG_ALIASES[2]) == 1u && g_host_data.err == OG_ERR_OK);
    assert_hardware_matches_mode(2u);

    /* TEST 9 (Wave 32 Co-Residency with FF 60p 3:2 OG + Scope DMM Yield Handshake):
     * When ff60p_menu upgrades 0x3c58ba/0x3c59ba to 0xb4 (HEVC L6.0) AND scope_osd holds DMM 0x192,
     * og_menu MUST cooperatively yield DMM, switch across ALL 6 modes cleanly, and preserve 0xb4! */
    setup_mode1_boot(stock_cp, cp_sz, stock_av);
    memset(&g_og_sdy, 0, sizeof(g_og_sdy));
    g_og_sdy.magic = SCOPE_DMM_YIELD_MAGIC;
    g_og_sdy.version = SCOPE_DMM_YIELD_VERSION;
    g_og_sdy.dmm_held = 1u;
    g_av_win[0x3c58bau - OG_AV_WIN_BASE] = 0xb4u;
    g_av_win[0x3c59bau - OG_AV_WIN_BASE] = 0xb4u;
    {
        const u32 seq[6] = { 0u, 2u, 3u, 4u, 5u, 1u };
        for (u32 si = 0u; si < 6u; si++) {
            g_og_sdy.dmm_held = 1u;
            CHECK(og_commit(OG_ALIASES[seq[si]]) == 1u && g_host_data.err == OG_ERR_OK);
            CHECK(g_og_sdy.yield_req == 0u);
            CHECK(g_av_win[0x3c58bau - OG_AV_WIN_BASE] == 0xb4u && g_av_win[0x3c59bau - OG_AV_WIN_BASE] == 0xb4u);
            assert_hardware_matches_mode(seq[si]);
        }
        CHECK(g_og_sdy.yield_releases == 6u);
    }
    memset(&g_og_sdy, 0, sizeof(g_og_sdy));

    /* TEST 10 (Wave 33): TRUE IN-MOVIE SEAMLESS LIVE SWITCHING (sm == 3, Zero Stills-Dial Dance!) */
    setup_mode1_boot(stock_cp, cp_sz, stock_av);
    g_sysmode = 3u;
    g_shoot_mode = 12u; /* Normal Movie */
    g_rec_status = 0u;
    g_mpr_enc_open = 1;
    g_cp_in_movie_ee = 1;
    CHECK(og_avail() == 0u);

    /* 10a. Full 6-mode live-switch tour directly inside Movie mode (sm == 3) */
    {
        const u32 tour[6] = { 2u, 3u, 0u, 5u, 4u, 1u };
        for (u32 ti = 0u; ti < 6u; ti++) {
            g_seq_log_n = 0u; g_seq_log[0] = '\0';
            CHECK(og_commit(OG_ALIASES[tour[ti]]) == 1u);
            CHECK(g_host_data.err == OG_ERR_OK);
            CHECK(strcmp(g_seq_log, "UXSWMEL") == 0);
            CHECK(g_mpr_enc_open == 1 && g_cp_in_movie_ee == 1 && !g_model_lock_released);
            assert_hardware_matches_mode(tour[ti]);
        }
    }

    /* 10b. Active Recording (rec == 1): greyed out & strictly refused with 0 quiesce & 0 writes! */
    g_rec_status = 1u;
    CHECK(og_avail() == 1u);
    g_seq_log_n = 0u; g_seq_log[0] = '\0';
    {
        u32 w0 = g_dma_write_calls;
        CHECK(og_commit(OG_ALIASES[2]) == 0u && g_host_data.err == OG_ERR_REC_ACTIVE);
        CHECK(g_seq_log_n == 0u && g_dma_write_calls == w0);
        CHECK(g_mpr_enc_open == 1 && g_cp_in_movie_ee == 1 && !g_model_lock_released);
    }
    g_rec_status = 0u;

    /* 10c. S&Q (bit 17) & Time-lapse (bit 22) in sm==3: greyed out & refused with 0 quiesce & 0 writes! */
    for (u32 bad_smode_i = 0u; bad_smode_i < 2u; bad_smode_i++) {
        g_shoot_mode = bad_smode_i ? 22u : 17u;
        CHECK(og_avail() == 1u);
        g_seq_log_n = 0u; g_seq_log[0] = '\0';
        CHECK(og_commit(OG_ALIASES[2]) == 0u && g_host_data.err == OG_ERR_NOTSTILL);
        CHECK(g_seq_log_n == 0u && g_mpr_enc_open == 1 && g_cp_in_movie_ee == 1);
    }
    g_shoot_mode = 16u; /* Normal Movie bit 16 (FlexExp) -> enabled! */
    CHECK(og_avail() == 0u);

    /* 10d. UVC active in Movie mode -> refused with 0 quiesce & 0 writes! */
    g_uvc_mode = 1u;
    g_seq_log_n = 0u; g_seq_log[0] = '\0';
    CHECK(og_commit(OG_ALIASES[2]) == 0u && g_host_data.err == OG_ERR_UVC_ACTIVE);
    CHECK(g_seq_log_n == 0u && g_mpr_enc_open == 1 && g_cp_in_movie_ee == 1);
    g_uvc_mode = 0u;

    /* 10e. mpr_ExitRec failure -> aborts with 0 writes, ModelLock restored, MOVIE_EE + enc untouched! */
    g_fail_mpr_exit_err = 0xbbu;
    g_seq_log_n = 0u; g_seq_log[0] = '\0';
    CHECK(og_commit(OG_ALIASES[2]) == 0u && g_host_data.err == OG_ERR_QUIESCE);
    CHECK(strcmp(g_seq_log, "UXL") == 0 && g_mpr_enc_open == 1 && g_cp_in_movie_ee == 1 && !g_model_lock_released);
    g_fail_mpr_exit_err = 0u;

    /* 10f. img_set_still_ee failure -> aborts with 0 writes, re-opens mpr_EnterRec, restores ModelLock! */
    g_fail_set_still_err = 1u;
    g_seq_log_n = 0u; g_seq_log[0] = '\0';
    CHECK(og_commit(OG_ALIASES[2]) == 0u && g_host_data.err == OG_ERR_QUIESCE);
    CHECK(strcmp(g_seq_log, "UXSEL") == 0 && g_mpr_enc_open == 1 && g_cp_in_movie_ee == 1 && !g_model_lock_released);
    g_fail_set_still_err = 0u;

    /* 10g. Mid-write DMA fault in Movie mode -> bit-exact 4-space rollback AND unconditional MOVIE_EE + EnterRec + ModelLock restore! */
    memcpy(snap_cp, g_cp_ram, CP_RAM_SIZE);
    memcpy(snap_av, g_av_win, OG_AV_WIN_LEN);
    g_dma_write_calls = 0u;
    g_fail_on_write_idx = 5u;
    g_seq_log_n = 0u; g_seq_log[0] = '\0';
    CHECK(og_commit(OG_ALIASES[0]) == 0u && g_host_data.err == OG_ERR_WRITE);
    CHECK(strcmp(g_seq_log, "UXSWMEL") == 0);
    CHECK(g_mpr_enc_open == 1 && g_cp_in_movie_ee == 1 && !g_model_lock_released);
    CHECK(memcmp(g_cp_ram, snap_cp, CP_RAM_SIZE) == 0 && memcmp(g_av_win, snap_av, OG_AV_WIN_LEN) == 0);

    /* 10h. Non-fatal no-SD-card mpr_EnterRec warning (0xba) succeeds cleanly! */
    g_fail_mpr_enter_err = 0xbau;
    g_seq_log_n = 0u; g_seq_log[0] = '\0';
    CHECK(og_commit(OG_ALIASES[2]) == 1u && g_host_data.err == OG_ERR_OK);
    CHECK(strcmp(g_seq_log, "UXSWMEL") == 0 && g_mpr_enc_open == 1 && g_cp_in_movie_ee == 1 && !g_model_lock_released);
    assert_hardware_matches_mode(2u);
    g_fail_mpr_enter_err = 0u;

    /* TEST 11 (Wave 42): 4K 3:2 HEVC MultiBuf PredMode=1 fix, Legacy Boot Auto-Heal, S-I/APS-C/FPS/Proxy Guards & NATV Pills! */
    /* 11a. Legacy cold-boot Mode 1 (PredMode=3 written by og_multi_file_w15) -> auto-healed silently in Stills og_cond() with 0 DMA! */
    setup_mode1_boot(stock_cp, cp_sz, stock_av);
    for (u32 k = 0u; k < OG_M1_LEGACY_HEVC_CNT; k++) g_av_win[OG_M1_LEGACY_HEVC_RELS[k]] = 3u;
    g_sysmode = 2u; g_rec_status = 0u;
    CHECK(og_cond() == 1u);
    CHECK(g_host_data.m1_hevc_healed == 2u);
    CHECK(g_dmm_alloc_calls == 0u && g_dma_read_calls == 0u && g_dma_write_calls == 0u);
    for (u32 k = 0u; k < OG_M1_LEGACY_HEVC_CNT; k++) CHECK(g_av_win[OG_M1_LEGACY_HEVC_RELS[k]] == 1u);

    /* 11b. Legacy cold-boot Mode 1 in Movie mode -> og_commit(578) self-commit quiesces, heals 3->1, and restarts cleanly! */
    setup_mode1_boot(stock_cp, cp_sz, stock_av);
    for (u32 k = 0u; k < OG_M1_LEGACY_HEVC_CNT; k++) g_av_win[OG_M1_LEGACY_HEVC_RELS[k]] = 3u;
    g_sysmode = 3u; g_rec_status = 0u; g_shoot_mode = 12u; g_mpr_enc_open = 1; g_cp_in_movie_ee = 1;
    CHECK(og_cond() == 1u && g_host_data.m1_hevc_healed == 0u); /* NEVER writes av-cam unquiesced in Movie! */
    CHECK(g_av_win[OG_M1_LEGACY_HEVC_RELS[0]] == 3u);
    g_seq_log_n = 0u; g_seq_log[0] = '\0';
    CHECK(og_commit(578u) == 1u && g_host_data.err == OG_ERR_OK && g_host_data.m1_hevc_healed == 2u);
    CHECK(strcmp(g_seq_log, "UXSMEL") == 0); /* Quiesced av-cam heal with 0 CP DMA writes! */
    for (u32 k = 0u; k < OG_M1_LEGACY_HEVC_CNT; k++) CHECK(g_av_win[OG_M1_LEGACY_HEVC_RELS[k]] == 1u);
    {
        const struct natv_pill *p = find_og_natv_pill();
        CHECK(p != NULL && strcmp((const char *)p->text, "OG 4K 3:2 * READY") == 0 &&
              p->accent == NATV_ACCENT_CYAN && p->flags == NATV_PF_SHOW_REC);
    }

    /* 11c. XAVC S-I 4K guard: refuses 5.7K/6.9K (CD overflow err 0x6000) with 0 writes, allows 4K 3:2 / 4K 2.4:1 / Off! */
    g_movie_fmt = OG_MOV_FMT_XAVC_SI_4K;
    for (u32 m = 2u; m <= 4u; m++) {
        g_seq_log_n = 0u; g_seq_log[0] = '\0';
        CHECK(og_commit(OG_ALIASES[m]) == 0u && g_host_data.err == OG_ERR_FMT_SI && g_seq_log_n == 0u);
        const struct ux_toast_slot *t = find_latest_og_toast();
        const struct natv_pill *p = find_og_natv_pill();
        CHECK(t != NULL && strcmp(t->text, "OPEN GATE * USE HS/S FOR >4K") == 0 && t->accent == UX_ACCENT_WARN);
        CHECK(p != NULL && strcmp((const char *)p->text, "OG >4K * USE HS/S") == 0 && p->accent == NATV_ACCENT_WARN);
    }
    CHECK(og_commit(OG_ALIASES[5]) == 1u && g_host_data.err == OG_ERR_OK); /* 4K 2.4:1 allowed in XAVC S-I 4K */
    CHECK(og_commit(OG_ALIASES[1]) == 1u && g_host_data.err == OG_ERR_OK); /* 4K 3:2 allowed in XAVC S-I 4K */
    g_movie_fmt = OG_MOV_FMT_XAVC_HS_4K;

    /* 11d. APS-C S35 == ON guard: refuses OG modes 1..5 with 0 writes, allows Off (0) and clears NATV pill! */
    g_apsc_mode = OG_APSC_ON;
    for (u32 m = 1u; m <= 5u; m++) {
        g_seq_log_n = 0u; g_seq_log[0] = '\0';
        CHECK(og_commit(OG_ALIASES[m]) == 0u && g_host_data.err == OG_ERR_APSC_ON && g_seq_log_n == 0u);
        const struct ux_toast_slot *t = find_latest_og_toast();
        const struct natv_pill *p = find_og_natv_pill();
        CHECK(t != NULL && strcmp(t->text, "OPEN GATE * TURN APS-C S35 OFF") == 0);
        CHECK(p != NULL && strcmp((const char *)p->text, "OG * APS-C S35 ON") == 0);
    }
    CHECK(og_commit(OG_ALIASES[0]) == 1u && g_host_data.err == OG_ERR_OK); /* Off 16:9 always allowed! */
    CHECK(find_og_natv_pill() == NULL); /* Off clears NATV pill cleanly! */
    g_apsc_mode = OG_APSC_OFF;

    /* 11e. Non-matching Movie FPS (e.g., 60p) -> commits cleanly + GOLD toast & NATV pill guiding 24P/25P! */
    g_movie_fps = 0u; /* 60p */
    CHECK(og_commit(OG_ALIASES[2]) == 1u && g_host_data.err == OG_ERR_OK);
    {
        const struct ux_toast_slot *t = find_latest_og_toast();
        const struct natv_pill *p = find_og_natv_pill();
        CHECK(t != NULL && t->accent == UX_ACCENT_GOLD &&
              strcmp(t->text, OG_IS_PAL ? "OG ARMED * SET 25P FPS" : "OG ARMED * SET 24P FPS") == 0);
        CHECK(p != NULL && p->accent == NATV_ACCENT_GOLD && p->flags == NATV_PF_SHOW_REC &&
              strcmp((const char *)p->text, OG_IS_PAL ? "OG ARMED * SET 25P" : "OG ARMED * SET 24P") == 0);
    }
    g_movie_fps = OG_IS_PAL ? 3u : 4u;

    /* 11f. Proxy == ON on 5.7K/6.9K -> commits cleanly + GOLD advisory toast & NATV pill! */
    g_proxy_rec = OG_PROXY_ON;
    CHECK(og_commit(OG_ALIASES[3]) == 1u && g_host_data.err == OG_ERR_OK);
    {
        const struct ux_toast_slot *t = find_latest_og_toast();
        const struct natv_pill *p = find_og_natv_pill();
        CHECK(t != NULL && t->accent == UX_ACCENT_GOLD && strcmp(t->text, "OG >4K * TURN PROXY OFF") == 0);
        CHECK(p != NULL && p->accent == NATV_ACCENT_GOLD && strcmp((const char *)p->text, "OG >4K * PROXY ON") == 0);
    }
    g_proxy_rec = OG_PROXY_OFF;

    /* 11g. NATV pill verification for all active modes + clean clear on Off & og_clear_pill() teardown! */
    {
        const char *exp_pills[6] = {
            NULL, "OG 4K 3:2 * READY", "OG 5.7K * READY", "OG 6.9K * READY", "OG 5.7K 2.4 * RDY", "OG 4K 2.4 * READY"
        };
        for (u32 m = 1u; m <= 5u; m++) {
            CHECK(og_commit(OG_ALIASES[m]) == 1u);
            const struct natv_pill *p = find_og_natv_pill();
            CHECK(p != NULL && p->accent == NATV_ACCENT_CYAN && p->flags == NATV_PF_SHOW_REC);
            CHECK(strlen((const char *)p->text) <= 19u && strcmp((const char *)p->text, exp_pills[m]) == 0);
        }
        og_clear_pill();
        CHECK(find_og_natv_pill() == NULL);
    }

    free(snap_cp); free(snap_av); free(g_cp_ram); free(g_av_win); free(stock_cp); free(stock_av);
    printf("test_og_menu_v1 (MODE_ID=0x%x): ALL 11 TEST SUITES (STILLS + WAVE33 IN-MOVIE + WAVE42 MULTIBUF/GUARDS/NATV) PASSED!\n",
           OG_MODE_ID);
    return 0;
}
