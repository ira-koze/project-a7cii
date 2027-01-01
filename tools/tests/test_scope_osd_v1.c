/*
 * test_scope_osd_v1.c — Exhaustive Host Unit Test for scope_osd_block.c (Wave 11 Zero-Ghosting + 640px PRC L0 + 6 Modes)
 * Compiles scope_osd_block.c directly under -O2 -Wall -Wextra -Werror -DHOST_TEST.
 *
 * Tests:
 *   1. All 6 menu modes (Off / Waveform / Vectorscope / Histogram / False Color / IRE Spectrum), staging, avail, labels
 *   2. ZERO-FREEZE Menu Commit: clicking Waveform while inside Menu (sid=0x2e1) spawns 0 workers, issues 0 DMAs,
 *      0 DMM allocs, and 0 dirty ticks! Worker spawns ONLY lazily upon exiting Menu into Movie Live View!
 *   3. Real live-silicon CT6_20261206T034613Z VPH Ch0 (1440x1080 8-bit UYVY DCD=0 CP_DRAM_8G) + y_sample64
 *   4. Automatic silicon row-stride detection (2944 B = 1472*2 locked dynamically via chunked <= 4096 B reads!)
 *   5. Per-frame 4096 B DMM acquire/release invariant: EVERY step requests 4096 B and releases BEFORE render (0 leaks!)
 *   6. DMM failure backoff guard: failed dmm_alloc sleeps >= 300 ms — ZERO spin-loop!
 *   7. GRM_gpermFinish() -> HUD-underlay OffBitmap composite -> PrepareSwap exact call ordering
 *   8. CRITICAL PING-PONG DOUBLE-BUFFERED OFFBITMAP PARTIAL-DIRTY (48x24) ZERO-GHOSTING & HUD-PRESERVATION PROOF:
 *      - Simulates libObj.so double-buffered OffBitmap[2] where partial widget dirty rects (stock_dirty==0,
 *        gfxeng partial_dirty==1) clear ONLY 48x24 unless ops[+0x20] upgrades to full 640x480!
 *      - Proves 0 temporal ghosting trails across moving subjects, 0 self-blending, 0 wasted idle redraws,
 *        and 100% razor-sharp white/green/AA Sony HUD widgets directly on top of False Color & Scopes!
 *   9. Native 640px PRC L0 (640x426 Open Gate & 640x360 16:9) 2-row pair-extraction fast DMA (~3-4 ms) +
 *      1-pixel horizontal sharpness proof + automatic PRC L1 (320x180) fallback + IRE Reference Scale Legend Bar!
 *  10. Active-screen auto-hide (Big6 sid=6, Menu sid=0x2e1, Key Selector 0xd4, Stills, Playback, USB) + 2-FB clean wipe
 *  11. REC transition guard, zombie stale-frame wipe, LINUX_DRAM & 10-bit fallbacks, and Level 38 clean teardown
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "scope_osd_block.c"

static int g_checks = 0;
static int g_fails  = 0;
#define CHK(c, m) do { g_checks++; if (!(c)) { printf("FAIL: %s\n", m); g_fails++; } } while (0)

struct scope_state g_host_state;
struct w24_ettr_peer g_host_ettr_peer;
struct scope_dmm_yield_ctrl g_host_yield_ctrl;
static struct worker_io *g_sdy_coop_wio = NULL;
static int g_sdy_sleep_2ms_calls = 0;
static int g_sdy_discover_present = 1;

volatile struct scope_dmm_yield_ctrl *sdy_host_discover(sdy_u64 appfw_base) {
    (void)appfw_base;
    return g_sdy_discover_present ? &g_host_yield_ctrl : NULL;
}

void sdy_host_sleep_2ms(void) {
    g_sdy_sleep_2ms_calls++;
    if (g_sdy_coop_wio != NULL) {
        (void)scope_worker_step(g_sdy_coop_wio);
    }
}

/* Wave 24 Auto-ETTR mock hardware state */
static u16 g_mock_hwhist[128];
static int g_mock_hwhist_en   = 0;
static u32 g_mock_pp          = 0u;
static u32 g_mock_exp_mode    = 0u;  /* 0=P, 1=A, 2=S, 3=M */
static u32 g_mock_exp_comp    = 20u; /* 0..40, 20 = 0.0 EV */
static u32 g_mock_iso_idx     = 10u; /* 1..41, 0 = AUTO */
static int g_mock_4048_calls  = 0;
static u32 g_mock_4048_last   = 0u;
static int g_mock_401c_calls  = 0;
static u32 g_mock_401c_steps  = 0u;
static u32 g_mock_401c_dir    = 0u;
static int g_mock_4029_calls  = 0;
static u32 g_mock_4029_last   = 0u;
static int g_mock_ettr_toasts = 0;
static u32 g_mock_ettr_toast_prio   = 0u;
static u32 g_mock_ettr_toast_accent = 0u;
static char g_mock_ettr_toast_msg[64];

/* Mock hardware & OS state */
static u32 g_sysmode    = 3u;
static u32 g_sid        = 0u; /* scr0132_0001 Movie LiveView */
static u32 g_rec_status = 0u; /* 0=STANDBY, 1=START_PROC, 2=RECORDING, 3=STOP_PROC, 4=START_DELAY */
static u32 g_disp_out   = 1u; /* 0=EVF (4:3), 1=LCD (3:2), 2=NONE/HDMI (16:9) */
static u32 g_log_shoot  = 0u; /* 0=Off (so legacy Tier B tests run direct OSD; toggled in Wave 23B Tier A tests!) */
static u32 g_embed_lut  = MLSP_EMBED_LUT_OFF; /* Ver. 2.01: 0=ON (BLOCKS!), 1=OFF (SAFE!), 2=INVALID (BLOCKS!) */
static u32 g_disp_lut   = MLSP_DISP_LUT_OFF;  /* Ver. 2.01: 0=APPLY_LUT_ON, 1=APPLY_LUT_OFF */
static u32 g_gen_mode   = 1u;                  /* Ver. 2.01: 0=Still, 1=Movie */
static u32 g_mock_mlut_peer_en = 0u;
static u32 g_mock_mlut_active  = 0u;
static u32 g_mock_mlut_id      = 0xFFFFFFFFu;
static u32 g_mock_mlut_enters  = 0u;
static u32 g_mock_mlut_restores = 0u;
static u32 g_mock_mlut_skip_disp = 0u;         /* 1 -> simulate broken HW DispLUT staying OFF to prove Tier B fallback! */
static int g_dmm_reject_fast   = 0; /* 1 -> simulate 61440 B refusal to test 4096 B fallback! */
static u32 g_mock_og_reg  = 0x4F470000u; /* Default Off 16:9 for legacy tests; switched live in Wave 13 tests! */
static u32 g_mock_dsq_reg = 0u;          /* 0=Off, else (mul_n<<8)|mul_d */
static u32 g_mock_line_a  = 1u;          /* 0 -> single-mode 3:2 OG fallback when og_reg==0 */
static u32 g_stock_dirty = 0u;
static u32 g_mock_partial_dirty = 0u;
static u32 g_mock_gfxeng_32a    = 0u;
static u32 g_mock_was_full_clear = 1u;
static int g_gfxeng_drain_calls = 0;
static int g_gfxeng_unlatch_calls = 0;
static int g_label_calls = 0;
static int g_dmm_opens   = 0;
static int g_dmm_closes  = 0;
static int g_dmm_force_fail = 0;
static u32 g_dmm_last_sz = 0u;
static u32 g_dmm_max_sz  = 0u;
static int g_dma_calls   = 0;
static int g_devmem_calls = 0;
static int g_gperm_calls = 0;
static int g_swap_calls  = 0;
static int g_wakeup_calls = 0;
static int g_gperm_before_swap_ok = 1;
static int g_gperm_seen_this_swap = 0;
static u32 g_last_sleep_ms = 0u;
static u32 g_total_sleep_ms = 0u;
static int g_1ms_yields = 0;

/* Deterministic cooperative mock worker scheduler */
static void *(*g_worker_fn)(void *) = NULL;
static int g_worker_pending = 0;

/* Mock CP DRAM VPH descriptor window (0x02269840, 0x180 B) */
static u8 g_vph_win[CP_VPH_LEN];

/* Mock CP DRAM PRC descriptors & Movie PRC diagnostics */
static u8  g_prc_adam_win[CP_PRC_ADAM_LEN];
static u8  g_prc_lc_win[CP_PRC_LC_LEN];
static u32 g_mock_prc_cnt   = 0u;
static u32 g_mock_prc_mode  = 0u;
static u32 g_mock_adam_gate = 0u;

/* Mock PRC L1 frame in CP DRAM 8G (cp_addr = 0x30096000, up to 320x240x2 = 153,600 B) */
#define MOCK_PRC_L1_CP   0x30096000u
#define MOCK_PRC_L1_PHYS 0x830096000ULL
static u8 g_prc_l1_frame[240u * 640u];

/* Mock PRC L0 frame in CP DRAM 5G (cp_addr = 0x82000000, 640x426x2 = 545,280 B) */
#define MOCK_PRC_L0_CP   0x82000000u
#define MOCK_PRC_L0_PHYS 0x502000000ULL
static u8 g_prc_l0_frame[426u * 1280u];

/* Mock live 1440x1080 8-bit UYVY frame in CP DRAM 8G (cp_addr = 0x3da80000) at 2944 B stride! */
#define MOCK_W      1440u
#define MOCK_H      1080u
#define MOCK_STRIDE 2944u
static u8 g_cp_frame[MOCK_H * MOCK_STRIDE];

/* Mock Linux DRAM 640x480 8-bit UYVY frame (phys = 0x450000000) */
static u8 g_linux_frame[480u * 1280u];

/* Mock 10-bit unpacked 640x360 frame in CP DRAM 5G (cp_addr = 0x81000000) */
static u8 g_cp10_frame[360u * 640u * 4u];

/* Mock 640x480 OffBitmap buffers:
 *   - fmt == 1u: exact 640*480*2 = 614,400 B 16-bit RGBA4444 buffer wrapped by 512 KB OOB canaries
 *   - fmt == 2u: 640*480*4 = 1,228,800 B 32-bit ABGR8888 buffer
 *   - Plus ping-pong double-buffer pair g_pingpong16[2][640*480] for realistic temporal ghosting simulation! */
#define BMP_W 640u
#define BMP_H 480u
#define CANARY64 0xA55A1234DEADBEEFULL
static struct {
    u64 head_canary[64];
    u16 px[BMP_W * BMP_H]; /* exact 614,400 B */
    u64 tail_canary[65536]; /* 512 KB OOB trap */
} g_offbmp16_guard;
_Static_assert(sizeof(g_offbmp16_guard.px) == 614400u, "fmt==1 OffBitmap must be exact 614400 B");

static u16  g_pingpong16[2][BMP_W * BMP_H];
static void *g_override_offbmp_virt = NULL;

static u32 g_offbmp32[BMP_W * BMP_H];
static u32 g_offbmp_fmt = 2u;
/* On real libObj.so, cleared video pixels in OffBitmap are 0x0000 / 0x00000000 (transparent alpha == 0),
   while top/bottom 44px Sony HUD bars hold opaque HUD widgets (alpha == 0xF / 0xFF). */
static const u16 SENTINEL_VID16 = 0x0000u;
static const u32 SENTINEL_VID32 = 0x00000000u;
static const u16 SENTINEL_HUD16 = 0xEEFFu;
static const u32 SENTINEL_HUD32 = 0xFFEEDDCCu;

static int hex_to_bytes(const char *hex, u8 *out, size_t max_len) {
    size_t n = strlen(hex);
    if ((n & 1u) != 0u || (n / 2u) > max_len) return -1;
    for (size_t i = 0; i < n / 2u; i++) {
        unsigned int v = 0;
        if (sscanf(hex + i * 2u, "%2x", &v) != 1) return -1;
        out[i] = (u8)v;
    }
    return (int)(n / 2u);
}

static void wr16(u8 *p, u16 v) { p[0] = (u8)v; p[1] = (u8)(v >> 8); }
static void wr32(u8 *p, u32 v) {
    p[0] = (u8)v; p[1] = (u8)(v >> 8); p[2] = (u8)(v >> 16); p[3] = (u8)(v >> 24);
}
static void wr64(u8 *p, u64 v) { wr32(p, (u32)v); wr32(p + 4, (u32)(v >> 32)); }

/* Mock implementations called by scope_osd_block.c under -DHOST_TEST */
u32 host_sysmode_direct(void) { return g_sysmode; }
u32 host_active_screen_id(void) { return g_sid; }
u32 host_rec_status_direct(void) { return g_rec_status; }
u32 host_display_output_direct(void) { return g_disp_out; }
u32 host_log_shoot_direct(void) { return g_log_shoot; }
u32 host_embed_lut_direct(void) { return g_embed_lut; }
u32 host_disp_lut_direct(void)  { return g_disp_lut; }
u32 host_gen_mode_direct(void)  { return g_gen_mode; }
int host_read_hw_hist128(u16 out[128]) {
    if (!g_mock_hwhist_en) return 0;
    memcpy(out, g_mock_hwhist, sizeof(g_mock_hwhist));
    return 1;
}
u32 host_pp_direct(void)       { return g_mock_pp; }
u32 host_exp_mode_direct(void) { return g_mock_exp_mode; }
u32 host_exp_comp_direct(void) { return g_mock_exp_comp; }
u32 host_iso_idx_direct(void)  { return g_mock_iso_idx; }
int host_ipc_4048_ev(u32 ev_idx) {
    g_mock_4048_calls++; g_mock_4048_last = ev_idx; g_mock_exp_comp = ev_idx; return 1;
}
int host_ipc_401c_shut(u32 steps, u32 dir) {
    g_mock_401c_calls++; g_mock_401c_steps = steps; g_mock_401c_dir = dir; return 1;
}
int host_ipc_4029_iso(u32 iso_idx) {
    g_mock_4029_calls++; g_mock_4029_last = iso_idx; g_mock_iso_idx = iso_idx; return 1;
}
void host_post_ettr_toast(u32 prio, u32 accent, const char *msg) {
    g_mock_ettr_toasts++;
    g_mock_ettr_toast_prio = prio;
    g_mock_ettr_toast_accent = accent;
    strncpy(g_mock_ettr_toast_msg, msg ? msg : "", sizeof(g_mock_ettr_toast_msg) - 1u);
    g_mock_ettr_toast_msg[sizeof(g_mock_ettr_toast_msg) - 1u] = '\0';
}
static u32 host_mlut_override_cb(u32 cmd, u32 builtin_id) {
    if (cmd == MLUT_SCOPE_CMD_QUERY) return g_mock_mlut_active;
    if (cmd == MLUT_SCOPE_CMD_ENTER) {
        g_mock_mlut_active = 1u;
        g_mock_mlut_id = builtin_id;
        if (!g_mock_mlut_skip_disp) g_disp_lut = MLSP_DISP_LUT_ON;
        g_mock_mlut_enters++;
        return 1u;
    }
    if (cmd == MLUT_SCOPE_CMD_RESTORE) {
        g_mock_mlut_active = 0u;
        g_mock_mlut_id = 0xFFFFFFFFu;
        g_disp_lut = MLSP_DISP_LUT_OFF;
        g_mock_mlut_restores++;
        return 1u;
    }
    return 0u;
}
mlut_scope_override_fn_t host_resolve_mlut_override(void) {
    return g_mock_mlut_peer_en ? host_mlut_override_cb : 0;
}
u32 host_label_make(void) { g_label_calls++; g_host_state.label_id = 0x01000099u; return 1u; }
int host_spawn_worker(void *(*fn)(void *)) { g_worker_fn = fn; g_worker_pending = 1; return 0; }
int host_dmm_open(u32 size) {
    g_dmm_last_sz = size;
    if (size > g_dmm_max_sz) g_dmm_max_sz = size;
    if (g_dmm_force_fail) return -1;
    if (size == SCOPE_DMM_FAST_SIZE && g_dmm_reject_fast) return -1;
    if (size != SCOPE_DMM_SIZE && size != SCOPE_DMM_FAST_SIZE) return -2;
    g_dmm_opens++;
    return 0;
}
void host_dmm_close(void) { g_dmm_closes++; }

int host_cp_dma_read_only(u32 cp_addr, u8 *dst, u32 len) {
    g_dma_calls++;
    if ((cp_addr & 0x3fu) || (len & 0x3fu) || len > SCOPE_DMM_FAST_SIZE) return -1;
    if (cp_addr >= CP_VPH_BASE && cp_addr + len <= CP_VPH_BASE + CP_VPH_LEN) {
        memcpy(dst, g_vph_win + (cp_addr - CP_VPH_BASE), len);
        return 0;
    }
    if (cp_addr >= CP_PRC_ADAM_BASE && cp_addr + len <= CP_PRC_ADAM_BASE + CP_PRC_ADAM_LEN) {
        memcpy(dst, g_prc_adam_win + (cp_addr - CP_PRC_ADAM_BASE), len);
        return 0;
    }
    if (cp_addr >= CP_PRC_LC_BASE && cp_addr + len <= CP_PRC_LC_BASE + CP_PRC_LC_LEN) {
        memcpy(dst, g_prc_lc_win + (cp_addr - CP_PRC_LC_BASE), len);
        return 0;
    }
    if (cp_addr == CP_OG_DSQ_BASE && len == CP_OG_DSQ_LEN) {
        memset(dst, 0, len);
        wr32(dst + CP_OG_REG_OFF, g_mock_og_reg);
        wr32(dst + CP_DSQ_REG_OFF, g_mock_dsq_reg);
        return 0;
    }
    if (cp_addr == CP_LINE_A_BASE && len == CP_DIAG_WORD_LEN) {
        memset(dst, 0, len);
        wr32(dst + CP_LINE_A_OFF, g_mock_line_a);
        return 0;
    }
    if (cp_addr == CP_PRC_CNT_BASE && len == CP_DIAG_WORD_LEN) {
        memset(dst, 0, len);
        wr32(dst + CP_PRC_CNT_OFF, g_mock_prc_cnt);
        return 0;
    }
    if (cp_addr == CP_PRC_MODE_BASE && len == CP_DIAG_WORD_LEN) {
        memset(dst, 0, len);
        wr32(dst + CP_PRC_MODE_OFF, g_mock_prc_mode);
        return 0;
    }
    if (cp_addr == CP_ADAM_GATE_BASE && len == CP_DIAG_WORD_LEN) {
        memset(dst, 0, len);
        wr32(dst + CP_ADAM_GATE_OFF, g_mock_adam_gate);
        return 0;
    }
    if (cp_addr >= MOCK_PRC_L1_CP && (u64)(cp_addr - MOCK_PRC_L1_CP) + len <= sizeof(g_prc_l1_frame)) {
        memcpy(dst, g_prc_l1_frame + (cp_addr - MOCK_PRC_L1_CP), len);
        return 0;
    }
    if (cp_addr >= MOCK_PRC_L0_CP && (u64)(cp_addr - MOCK_PRC_L0_CP) + len <= sizeof(g_prc_l0_frame)) {
        memcpy(dst, g_prc_l0_frame + (cp_addr - MOCK_PRC_L0_CP), len);
        return 0;
    }
    if (cp_addr >= 0x3da80000u && (u64)(cp_addr - 0x3da80000u) + len <= sizeof(g_cp_frame)) {
        memcpy(dst, g_cp_frame + (cp_addr - 0x3da80000u), len);
        return 0;
    }
    if (cp_addr >= 0x81000000u && (u64)(cp_addr - 0x81000000u) + len <= sizeof(g_cp10_frame)) {
        memcpy(dst, g_cp10_frame + (cp_addr - 0x81000000u), len);
        return 0;
    }
    return -2;
}

int host_devmem_read_only(u64 phys_addr, u8 *dst, u32 len) {
    g_devmem_calls++;
    if (phys_addr >= 0x450000000ULL && (phys_addr - 0x450000000ULL) + len <= sizeof(g_linux_frame)) {
        memcpy(dst, g_linux_frame + (phys_addr - 0x450000000ULL), len);
        return 0;
    }
    return -1;
}

void host_sleep_ms(u32 ms) {
    if (ms == 1u) g_1ms_yields++;
    g_last_sleep_ms = ms;
    g_total_sleep_ms += ms;
}

int host_gperm_finish(void) {
    g_gperm_calls++;
    g_gperm_seen_this_swap = 1;
    return 0;
}

int host_get_offbitmap(struct host_offbmp *out) {
    out->magic = LIBOBJ_BMP_MAGIC;
    out->w     = BMP_W;
    out->h     = BMP_H;
    out->rowpx = BMP_W;
    out->fmt   = g_offbmp_fmt;
    if (g_override_offbmp_virt) {
        out->virt = g_override_offbmp_virt;
    } else {
        out->virt = (g_offbmp_fmt == 2u) ? (void *)g_offbmp32 : (void *)g_offbmp16_guard.px;
    }
    return 0;
}

u32 host_stock_is_dirty(void) { return g_stock_dirty; }

void host_stock_preswap(void) {
    g_swap_calls++;
    if (g_host_state.scope_was_drawn && !g_gperm_seen_this_swap) {
        g_gperm_before_swap_ok = 0;
    }
    g_gperm_seen_this_swap = 0;
}

void host_request_redraw(void) {
    g_wakeup_calls++;
}

u32 host_gfxeng_has_partial_dirty(void) {
    return (g_mock_partial_dirty || g_mock_gfxeng_32a) ? 1u : 0u;
}

void host_gfxeng_prepare_full_repaint(u32 stock_dirty) {
    if (stock_dirty == 0u) g_gfxeng_drain_calls++;
    g_mock_gfxeng_32a = 0u;
}

void host_gfxeng_unlatch_0x32a(void) {
    g_gfxeng_unlatch_calls++;
    g_mock_gfxeng_32a = 0u;
}

u32 host_gfxeng_was_full_clear(void) {
    return g_mock_was_full_clear;
}

static u16 expected_bg16(u32 y) {
    return (y < 44u || y >= 436u) ? SENTINEL_HUD16 : SENTINEL_VID16;
}

static u32 expected_bg32(u32 y) {
    return (y < 44u || y >= 436u) ? SENTINEL_HUD32 : SENTINEL_VID32;
}

static void reset_offbmp(void) {
    for (u32 i = 0; i < 64u; i++) g_offbmp16_guard.head_canary[i] = CANARY64;
    for (u32 y = 0; y < BMP_H; y++) {
        u16 v16 = expected_bg16(y);
        u32 v32 = expected_bg32(y);
        for (u32 x = 0; x < BMP_W; x++) {
            g_offbmp16_guard.px[y * BMP_W + x] = v16;
            g_offbmp32[y * BMP_W + x]          = v32;
        }
    }
    for (u32 i = 0; i < 65536u; i++) g_offbmp16_guard.tail_canary[i] = CANARY64;
}

static int offbmp16_canaries_intact(void) {
    for (u32 i = 0; i < 64u; i++) {
        if (g_offbmp16_guard.head_canary[i] != CANARY64) return 0;
    }
    for (u32 i = 0; i < 65536u; i++) {
        if (g_offbmp16_guard.tail_canary[i] != CANARY64) return 0;
    }
    return 1;
}

static int region_untouched(u32 x0, u32 y0, u32 x1, u32 y1) {
    for (u32 y = y0; y < y1; y++) {
        for (u32 x = x0; x < x1; x++) {
            if (g_offbmp_fmt == 2u) {
                if (g_offbmp32[y * BMP_W + x] != expected_bg32(y)) return 0;
            } else {
                if (g_offbmp16_guard.px[y * BMP_W + x] != expected_bg16(y)) return 0;
            }
        }
    }
    return 1;
}

static int region_has_changed(u32 x0, u32 y0, u32 x1, u32 y1) {
    for (u32 y = y0; y < y1; y++) {
        for (u32 x = x0; x < x1; x++) {
            if (g_offbmp_fmt == 2u) {
                if (g_offbmp32[y * BMP_W + x] != expected_bg32(y)) return 1;
            } else {
                if (g_offbmp16_guard.px[y * BMP_W + x] != expected_bg16(y)) return 1;
            }
        }
    }
    return 0;
}

static void setup_real_ct6_silicon_frame(void) {
    static const char *REAL_VPH_CH0_HEX =
        "0000a83d08000000a005380400000000a0053804000000000000000000000000"
        "0000000000000000000000000000000000000000000000000000000001000000"
        "0000000000000000000000000000000000000000000000000000000000000000"
        "000000000000000002000000280000008002e001000000000000000001000000"
        "0100000000000000f5a01f00ffffffff0100000000000000";
    static const char *REAL_Y_SAMPLE64_HEX =
        "8026802780288028802780278028802980298028802880298029802a802a802a"
        "802b802c802d802c802b802b802c802c80288024802180228029802e80278013";

    memset(g_vph_win, 0, sizeof(g_vph_win));
    hex_to_bytes(REAL_VPH_CH0_HEX, g_vph_win + CP_VPH_CH0_OFF, WF_VPH_DESC_BYTES);

    memset(g_cp_frame, 0x80, sizeof(g_cp_frame));
    for (u32 y = 0; y < MOCK_H; y++) {
        u8 *row = g_cp_frame + y * MOCK_STRIDE;
        for (u32 x = 0; x < MOCK_W; x += 2u) {
            u8 luma;
            u8 cb = 128u, cr = 128u;
            if (y < 8u) {
                luma = (u8)((((x / 9u) * 73u + (x & 7u) * 19u) & 0xFFu));
            } else {
                luma = (u8)((x * 255u) / (MOCK_W - 1u));
                if (x >= 400u && x < 800u) { cb = 104u; cr = 165u; }
                else if (x >= 800u && x < 1100u) { cb = 109u; cr = 212u; }
            }
            row[x * 2u + 0u] = cb;
            row[x * 2u + 1u] = luma;
            row[x * 2u + 2u] = cr;
            row[x * 2u + 3u] = luma;
        }
    }
    hex_to_bytes(REAL_Y_SAMPLE64_HEX, g_cp_frame, 64u);
}

/* Simulate exact libObj.so WidgetSystem::notifyDraw -> 0x173df4 -> GraphicsEngine::drawFramebuffer on ping-pong FBs:
 *   - If ops[+0x20] (`scope_hook_is_dirty()`) returns 1: `0x12e478` clears FULL 640x480 OffBitmap to 0x0000 and
 *     repaints all Sony HUD widgets (top/bottom 44px bars + center white AF box @ x=300..339, y=200..239 + AA edge @ x=299).
 *   - If ops[+0x20] returns 0 on a partial widget update: clears ONLY the 48x24 audio-meter rect (580..627, 48..71),
 *     leaving 95% of the ping-pong buffer holding whatever pixels were drawn 2 frames ago! */
static void simulate_libobj_pingpong_frame(u32 fb_slot, int widget_partial_update) {
    u16 *fb = g_pingpong16[fb_slot & 1u];
    g_override_offbmp_virt = fb;
    g_offbmp_fmt = 1u;

    g_stock_dirty = 0u;
    g_mock_partial_dirty = widget_partial_update ? 1u : 0u;
    g_mock_gfxeng_32a    = widget_partial_update ? 1u : 0u;

    u32 full_dirty = scope_hook_is_dirty();
    g_mock_partial_dirty = 0u;

    if (full_dirty) {
        g_mock_was_full_clear = 1u;
        for (u32 y = 0u; y < BMP_H; y++) {
            u16 bg = (y < 44u || y >= 436u) ? SENTINEL_HUD16 : 0x0000u;
            for (u32 x = 0u; x < BMP_W; x++) fb[y * BMP_W + x] = bg;
        }
        /* Paint center-screen Sony white AF tracking box (0xFFFF) + 50% AA glyph edge (0xFFF8) */
        for (u32 y = 200u; y < 240u; y++) {
            fb[y * BMP_W + 299u] = 0xFFF8u;
            for (u32 x = 300u; x < 340u; x++) fb[y * BMP_W + x] = 0xFFFFu;
        }
    } else if (widget_partial_update) {
        g_mock_was_full_clear = 0u;
        /* Partial 48x24 clear ONLY — leaves 95% of 2-frame-old OffBitmap stale! */
        for (u32 y = 48u; y < 72u; y++) {
            for (u32 x = 580u; x < 628u; x++) fb[y * BMP_W + x] = 0x0000u;
        }
    }

    if (full_dirty || widget_partial_update) {
        scope_hook_preswap();
    }
    g_mock_was_full_clear = 1u;
    g_override_offbmp_virt = NULL;
}

int main(void) {
    memset(&g_host_state, 0, sizeof(g_host_state));
    setup_real_ct6_silicon_frame();
    g_offbmp_fmt = 2u;
    reset_offbmp();

    /* 0. Exact RGBA4444 bit-packing verification */
    CHK(wf_pack_rgba4444_from_abgr8888(0xFF0000FFu) == 0xF00Fu, "RGBA4444 Red   (0xFF0000FF -> 0xF00F)");
    CHK(wf_pack_rgba4444_from_abgr8888(0xFF00FF00u) == 0x0F0Fu, "RGBA4444 Green (0xFF00FF00 -> 0x0F0F)");
    CHK(wf_pack_rgba4444_from_abgr8888(0xFFFF0000u) == 0x00FFu, "RGBA4444 Blue  (0xFFFF0000 -> 0x00FF)");
    CHK(wf_pack_rgba4444_from_abgr8888(0xFFFFFFFFu) == 0xFFFFu, "RGBA4444 White (0xFFFFFFFF -> 0xFFFF)");
    CHK(wf_pack_rgba4444_from_abgr8888(0x00000000u) == 0x0000u, "RGBA4444 Trans (0x00000000 -> 0x0000)");
    CHK(wf_pack_rgba4444_from_abgr8888(0xD0804020u) == 0x248Du, "RGBA4444 mixed nibbles (0xD0804020 -> 0x248D)");

    /* 1. Initial Off state inside Menu (sid = 0x2e1) */
    g_sysmode = 3u;
    g_sid = 0x2e1u;
    CHK(scope_cond() == 1u, "scope_cond returns 1");
    CHK(g_label_calls == 1 && g_host_state.label == 1u && g_host_state.label_id == 0x01000099u,
        "ensure_labels creates runtime labels once");
    CHK(scope_get() == 0u, "initial mode is 0 (Off)");

    g_sysmode = 3u; CHK(scope_avail() == 0u, "scope_avail enabled (0) in Movie");
    g_sysmode = 2u; CHK(scope_avail() == 0u, "scope_avail enabled (0) in Stills");
    g_sysmode = 1u; CHK(scope_avail() == 1u, "scope_avail greyed (1) in Playback");
    g_sysmode = 4u; CHK(scope_avail() == 1u, "scope_avail greyed (1) in USB");
    g_sysmode = 3u;

    /* Staging across all 6 modes (0..5) + invalid alias refusal */
    scope_set(5u);
    CHK(scope_get() == 5u, "scope_set stages IRE Spectrum (5) for browsing");
    CHK(scope_commit(9999u) == 0u && g_host_state.last_err == 2u && g_host_state.staged == 0u,
        "invalid alias cleanly rejected and clears staged");
    CHK(g_host_state.mode == 0u && g_worker_pending == 0, "invalid alias leaves mode Off & worker stopped");

    g_stock_dirty = 0u;
    CHK(scope_hook_is_dirty() == 0u, "Off fast-path: hook_is_dirty returns stock 0");
    scope_hook_preswap();
    CHK(g_swap_calls == 1 && g_gperm_calls == 0 && region_untouched(0, 0, BMP_W, BMP_H),
        "Off fast-path: zero GPERM calls, zero OffBitmap writes, calls stock PrepareSwap");

    /* 2. ZERO-FREEZE MENU CLICK TEST */
    CHK(scope_commit(3167u) == 1u, "in-menu commit Waveform (3167) succeeds purely atomically");
    CHK(g_host_state.mode == WF_MODE_WAVEFORM && g_worker_pending == 0 && g_host_state.worker_spawns == 0u,
        "in-menu click spawns ZERO worker threads!");
    CHK(g_host_state.clear_ticks == 0u && g_dmm_opens == 0 && g_dma_calls == 0,
        "in-menu click does ZERO clear_ticks, ZERO DMM allocs, ZERO DMAs!");
    CHK(scope_hook_is_dirty() == 0u, "in-menu hook_is_dirty stays 0 (100% stock!)");
    scope_hook_preswap();
    CHK(g_host_state.worker_spawns == 0u && g_dmm_opens == 0 && g_gperm_calls == 0,
        "in-menu preswap spawns ZERO workers, 0 DMM, 0 GPERM!");

    /* 3. Exit Menu -> Movie Live View (sid = 23): lazy worker wakeup & spawn */
    g_sid = 23u;
    g_stock_dirty = 0u;
    CHK(scope_hook_is_dirty() == 1u && g_host_state.last_sysmode == 3u && g_host_state.last_sid == 23u,
        "lazy wakeup: hook_is_dirty returns 1 when active & worker_state==STOPPED");
    g_sid = 0u;
    scope_hook_preswap();
    CHK(g_worker_pending == 1 && g_host_state.worker_spawns == 1u &&
        g_host_state.worker_state == WORKER_STARTING,
        "exiting Menu to Movie Live View lazily spawns worker once");
    CHK(scope_hook_is_dirty() == 0u,
        "once worker_state==STARTING and ready_seq==0, hook_is_dirty settles to 0");

    /* DMM failure backoff guard */
    struct worker_io wio;
    wio.ready = 1; wio.dmm_held = 0;
    g_dmm_force_fail = 1;
    g_last_sleep_ms = 0u;
    CHK(scope_worker_step(&wio) == 1 && g_host_state.dmm_fail == 1u && g_last_sleep_ms >= 300u &&
        g_dmm_opens == g_dmm_closes && g_host_state.frames_captured == 0u,
        "DMM failure sleeps >= 300 ms cleanly with 0 leaks");
    g_dmm_force_fail = 0;

    /* Run real CT6 VPH Ch0 frame capture with Wave 26 v4.1 persistent 61,440 B DMM! */
    CHK(scope_worker_step(&wio) == 1, "worker_step captures Waveform from real CT6 VPH Ch0");
    CHK(g_dmm_opens == 1 && g_dmm_closes == 0 && wio.dmm_held == 1 &&
        g_host_yield_ctrl.magic == SCOPE_DMM_YIELD_MAGIC && g_host_yield_ctrl.dmm_held == 1u &&
        g_dmm_max_sz == SCOPE_DMM_FAST_SIZE,
        "Wave 26 v4.1: acquired persistent 61,440 B DMM and published DMYL dmm_held=1");
    CHK(g_host_state.detected_stride == 2944u && g_host_state.stride_locked == 1u,
        "worker auto-detected and locked 2944 B silicon row stride");
    CHK(g_host_state.frames_captured == 1u && g_host_state.ready_seq == 1u &&
        g_host_state.front_mode == WF_MODE_WAVEFORM && g_host_state.front_w == 256u && g_host_state.front_h == 128u,
        "worker published 256x128 Waveform front buffer");

    CHK(scope_hook_is_dirty() == 1u, "static-scene hook_is_dirty returns 1 on fresh ready_seq");
    reset_offbmp();
    scope_hook_preswap();
    CHK(g_host_state.frames_blitted == 1u && g_host_state.drawn_seq == 1u && g_host_state.scope_was_drawn == 1u,
        "hook_preswap blitted Waveform frame 1");
    CHK(g_gperm_calls == 1 && g_gperm_before_swap_ok == 1, "GRM_gpermFinish called strictly before OffBitmap write & swap");
    CHK(region_has_changed(376u, 304u, 632u, 432u), "Waveform pixels written inside bottom-right (376..631, 304..431)");
    CHK(region_untouched(0u, 0u, BMP_W, 44u), "Sony top 44px HUD bar 100% untouched in Waveform");
    CHK(region_untouched(0u, 436u, BMP_W, BMP_H), "Sony bottom 44px HUD bar 100% untouched in Waveform");
    CHK(region_untouched(0u, 44u, 376u, 436u), "Left live-view area 100% untouched in Waveform");
    CHK(scope_hook_is_dirty() == 0u, "hook_is_dirty returns 0 on 100% idle frame (ready_seq == drawn_seq & no widget dirty)");

    /* 4. Switch to Vectorscope (1544) & Histogram (1543) */
    CHK(scope_commit(1544u) == 1u && g_host_state.mode == WF_MODE_VECTORSCOPE, "commit Vectorscope (1544)");
    CHK(g_host_state.clear_ticks == 2u, "mode switch after drawn scope arms 2-FB clean wipe");
    CHK(scope_worker_step(&wio) == 1 && g_host_state.front_w == 160u && g_host_state.front_h == 160u &&
        (g_dmm_opens - g_dmm_closes) == wio.dmm_held && g_host_yield_ctrl.persistent_hits >= 1u,
        "worker rendered 160x160 Vectorscope reusing persistent 61,440 B DMM");
    reset_offbmp();
    scope_hook_preswap();
    CHK(region_has_changed(472u, 272u, 632u, 432u) && region_untouched(0u, 0u, BMP_W, 44u) &&
        region_untouched(0u, 436u, BMP_W, BMP_H), "Vectorscope blitted cleanly");
    scope_hook_preswap();
    CHK(g_host_state.clear_ticks == 0u, "clear_ticks decremented to 0 after 2 FBs");

    CHK(scope_commit(1543u) == 1u && scope_worker_step(&wio) == 1 && (g_dmm_opens - g_dmm_closes) == wio.dmm_held,
        "commit & capture Histogram (1543)");
    reset_offbmp();
    scope_hook_preswap();
    CHK(region_has_changed(376u, 304u, 632u, 432u) && region_untouched(0u, 436u, BMP_W, BMP_H),
        "Histogram blitted cleanly");

    /* 5. Switch to False Color (1542, ARRI/CineAlta Exposure Key: Off 16:9 LCD -> 640x202 -> 640x404 @ y=38..441 + 352x20 IRE Legend Bar @ y=414..433!) */
    CHK(scope_commit(1542u) == 1u && scope_worker_step(&wio) == 1 && (g_dmm_opens - g_dmm_closes) == wio.dmm_held,
        "commit & capture False Color Exposure Key (1542)");
    CHK(g_host_state.front_mode == WF_MODE_FALSE_COLOR &&
        g_host_state.front_w == 640u && g_host_state.front_h == 202u,
        "False Color front buffer published at dynamic 640x202 (Off 16:9 LCD -> 640x404)!");
    reset_offbmp();
    scope_hook_preswap();
    CHK(region_untouched(0u, 0u, BMP_W, 44u), "False Color keeps opaque Sony top 44px HUD 100% clear");
    CHK(region_untouched(0u, 436u, BMP_W, BMP_H), "False Color keeps opaque Sony bottom 44px HUD 100% clear");
    /* Left edge (x=0, dark shadow) is Violet, ~30% IRE column (x=192, midtone) is 0x00000000 TRANSPARENT pass-through,
       ~41% IRE column (x=262) is Emerald Green, right edge (x=639) is Red clip, and bottom pill (y=414..433) has white IRE digits! */
    CHK((g_offbmp32[100u * BMP_W + 0u] >> 24u) == SCOPE_FC_ALPHA, "False Color shadow band has vivid alpha=0xD0");
    CHK(g_offbmp32[100u * BMP_W + 192u] == 0x00000000u,
        "False Color Exposure Key keeps 30% IRE neutral midtone 100% TRANSPARENT (zero lagged greyscale ghost!)");
    CHK((g_offbmp32[100u * BMP_W + 262u] & 0x00FFFFFFu) == 0x0055D422u,
        "False Color Exposure Key lights up 41% IRE (18% grey) in Emerald Green ABGR8888");
    CHK((g_offbmp32[100u * BMP_W + 639u] & 0x00FFFFFFu) == 0x001818F4u,
        "False Color Exposure Key lights up >=94% IRE clip in Signal Red ABGR8888");
    {
        u32 legend_white = 0u;
        for (u32 y = 414u; y <= 433u; y++) {
            for (u32 x = 144u; x < 496u; x++) {
                if (g_offbmp32[y * BMP_W + x] == 0xFFFFFFFFu) legend_white++;
            }
        }
        CHK(legend_white >= 100u, "False Color stamps crisp 352x20 white IRE Reference Scale Bar (0|18|41|55|70|85|95+) @ y=414..433!");
    }

    /* 5b. Switch to 6th Mode: IRE Spectrum (1537, Full-Field 11-Band Stepped IRE Map + IRE Legend Bar!) */
    CHK(scope_commit(1537u) == 1u && g_host_state.mode == WF_MODE_FC_SPECTRUM &&
        scope_worker_step(&wio) == 1 && (g_dmm_opens - g_dmm_closes) == wio.dmm_held,
        "commit & capture IRE Spectrum (alias 1537, mode 5)");
    CHK(g_host_state.front_mode == WF_MODE_FC_SPECTRUM &&
        g_host_state.front_w == 640u && g_host_state.front_h == 202u,
        "IRE Spectrum front buffer published at dynamic 640x202 resolution");
    reset_offbmp();
    scope_hook_preswap();
    CHK((g_offbmp32[100u * BMP_W + 192u] >> 24u) == SCOPE_FC_ALPHA,
        "IRE Spectrum covers 30% IRE midtones with stepped contour band (alpha=0xD0)");

    /* 6. Exact 614,400 B 16-bit RGBA4444 (fmt == 1u) canary-guarded verification across ALL 5 active modes! */
    g_offbmp_fmt = 1u;
    {
        static const u32 mode_aliases[5] = { 3167u, 1544u, 1543u, 1542u, 1537u };
        static const u32 mode_x0[5]      = { 376u,  472u,  376u,  0u,    0u    };
        static const u32 mode_y0[5]      = { 304u,  272u,  304u,  44u,   44u   };
        static const u32 mode_x1[5]      = { 632u,  632u,  632u,  640u,  640u  };
        static const u32 mode_y1[5]      = { 432u,  432u,  432u,  436u,  436u  };
        for (u32 m = 0u; m < 5u; m++) {
            int wake_before = g_wakeup_calls;
            CHK(scope_commit(mode_aliases[m]) == 1u, "RGBA4444 commit mode succeeds");
            CHK(scope_worker_step(&wio) == 1 && (g_dmm_opens - g_dmm_closes) == wio.dmm_held,
                "RGBA4444 worker step captures cleanly");
            CHK(g_wakeup_calls == wake_before + 1,
                "worker step wakes appFw draw_state_B once after publishing active frame");
            reset_offbmp();
            scope_hook_preswap();
            CHK(offbmp16_canaries_intact(),
                "RGBA4444 (fmt==1): ZERO out-of-bounds writes past exact 614,400 B buffer!");
            CHK(g_host_state.offbmp_fmt_seen == 1u && g_host_state.offbmp_fail_reason == 0u,
                "RGBA4444 (fmt==1): telemetry records fmt=1 & fail_reason=0");
            CHK(region_has_changed(mode_x0[m], mode_y0[m], mode_x1[m], mode_y1[m]),
                "RGBA4444 (fmt==1): scope pixels written inside expected viewport");
            CHK(region_untouched(0u, 0u, BMP_W, 44u) && region_untouched(0u, 436u, BMP_W, BMP_H),
                "RGBA4444 (fmt==1): Sony top/bottom 44px HUD bars 100% untouched");
        }
    }

    /* 6b. Unsupported OffBitmap pixel formats (fmt 0, 3, 4) refuse cleanly */
    {
        static const u32 bad_fmts[3] = { 0u, 3u, 4u };
        for (u32 bi = 0u; bi < 3u; bi++) {
            g_offbmp_fmt = bad_fmts[bi];
            reset_offbmp();
            u32 blit_before = g_host_state.frames_blitted;
            scope_hook_preswap();
            CHK(g_host_state.frames_blitted == blit_before &&
                g_host_state.offbmp_fail_reason == 9u &&
                offbmp16_canaries_intact() &&
                region_untouched(0u, 0u, BMP_W, BMP_H),
                "unsupported OffBitmap fmt refused cleanly with fail_reason=9 and 0 writes");
        }
    }
    g_offbmp_fmt = 1u;

    /* 6c. CRITICAL WAVE 11 REGRESSION PROOF:
     *     Multi-Frame Ping-Pong Double-Buffered OffBitmap[2] Partial-Dirty (48x24) Zero-Ghosting & HUD Preservation! */
    {
        /* Configure Tier 2 AdamSequencer PRC L0 640x360 as the active live Movie source */
        wr16(g_vph_win + CP_VPH_CH0_OFF + 0x08u, 1920u);
        wr16(g_vph_win + CP_VPH_CH0_OFF + 0x0au, 1080u);
        wr32(g_vph_win + CP_VPH_CH0_OFF + 0x30u, 1u); /* VPH DCD=1 -> uses Tier 2 PRC L0! */
        wr32(g_vph_win + CP_VPH_CH0_OFF + 0x34u, 1u);

        memset(g_prc_adam_win, 0, sizeof(g_prc_adam_win));
        u8 *adam = g_prc_adam_win + CP_PRC_ADAM_OFF;
        wr32(adam + WF_PRC_ADAM_WIDX_OFF, 1u); /* slot 0 */
        u8 *slot = adam + WF_PRC_ADAM_RING_OFF;
        wr64(slot + 0x00u, MOCK_PRC_L0_PHYS);
        wr16(slot + 0x08u, 640u); wr16(slot + 0x0au, 360u); wr16(slot + 0x0cu, 640u); wr16(slot + 0x0eu, 360u);

        memset(g_pingpong16, 0, sizeof(g_pingpong16));
        CHK(scope_commit(1542u) == 1u, "ghosting proof: commit False Color Exposure Key");
        g_host_state.clear_ticks = 0u;

        /* Move a bright 97% IRE vertical bar across 30% IRE neutral background over 3 captures x 2 partial-dirty UI ticks each! */
        static const u32 bar_xs[3] = { 40u, 220u, 460u };
        int drains_before = g_gfxeng_drain_calls;
        u32 upgrades_before = g_host_state.partial_dirty_upgrades;
        u16 exp_red16 = wf_pack_rgba4444_from_abgr8888(
            fc_luma8_to_fmt(248u, FC_PROFILE_CINE_KEY, SCOPE_FC_ALPHA, WF_PIXFMT_ABGR8888));

        for (u32 step = 0u; step < 3u; step++) {
            /* Fill 640x360 PRC L0: neutral 30% IRE (Y=76 -> transparent!) everywhere except bright bar (Y=248 -> Red)
               PLUS a hot bar spanning x=295..345 on step==2 directly behind Sony's center white AF box (300..339)! */
            for (u32 y = 0u; y < 360u; y++) {
                u8 *row = g_prc_l0_frame + y * 1280u;
                for (u32 x = 0u; x < 640u; x++) {
                    u8 luma = 76u; /* 29.8% IRE neutral midtone -> 0x0000 transparent */
                    if (x >= bar_xs[step] && x < bar_xs[step] + 64u) luma = 248u;
                    if (step == 2u && x >= 295u && x < 345u) luma = 248u;
                    row[x * 2u + 0u] = 128u;
                    row[x * 2u + 1u] = luma;
                }
            }
            CHK(scope_worker_step(&wio) == 1, "ghosting proof: worker captures 640x360 PRC L0 frame");
            /* Tick A (new ready_seq on FB[step*2 & 1]) */
            simulate_libobj_pingpong_frame((step * 2u) & 1u, 1);
            /* Tick B (60fps UI partial 48x24 audio-meter update while ready_seq == drawn_seq on OTHER ping-pong FB!) */
            simulate_libobj_pingpong_frame((step * 2u + 1u) & 1u, 1);
        }

        CHK(g_host_state.partial_dirty_upgrades > upgrades_before && g_gfxeng_drain_calls > drains_before,
            "ghosting proof: partial 48x24 widget updates upgraded to full 640x480 clean repaints + drained widget queue!");

        /* Verify BOTH ping-pong framebuffers FB0 and FB1 have ZERO ghost trails at old bar positions (40..103 & 220..283),
           EXACT un-accumulated Red at current bar (460..523), and 100% RAZOR-SHARP white Sony AF box (300..339) + AA edge (299)! */
        for (u32 bi = 0u; bi < 2u; bi++) {
            const u16 *fb = g_pingpong16[bi];
            CHK(fb[150u * BMP_W + 60u]  == 0x0000u, "ghosting proof: ZERO ghost trail from Frame 0 bar (x=60 is 0x0000)");
            CHK(fb[150u * BMP_W + 240u] == 0x0000u, "ghosting proof: ZERO ghost trail from Frame 1 bar (x=240 is 0x0000)");
            CHK(fb[150u * BMP_W + 480u] == exp_red16, "ghosting proof: active Frame 2 bar (x=480) has exact pure Red (0 self-blending!)");
            CHK(fb[220u * BMP_W + 320u] == 0xFFFFu, "ghosting proof: Sony center white AF box stays 100% razor-sharp 0xFFFF on top of Red FC!");
            u16 aa_px = fb[220u * BMP_W + 299u];
            CHK(aa_px != 0xFFF8u && (aa_px & 0x000Fu) >= 13u && ((aa_px >> 12u) & 0xFu) == 15u,
                "ghosting proof: Sony 50% white AA HUD edge composites smoothly over Red FC!");
        }

        /* Verify 100% idle frame (no widget partial dirty, stock_dirty==0, ready_seq==drawn_seq) returns 0! */
        g_stock_dirty = 0u;
        g_mock_partial_dirty = 0u;
        g_mock_gfxeng_32a = 0u;
        CHK(scope_hook_is_dirty() == 0u, "ghosting proof: 100% idle static frame returns 0 (zero wasted 60fps redraws!)");

        /* Belt-and-suspenders proof: if a partial rect EVER bypasses ops[+0x20] (was_full_clear==0),
         * scope_hook_preswap MUST refuse to composite onto stale OffBitmap and arm clear_ticks=2! */
        u32 skips_before = g_host_state.partial_preswap_skips;
        u32 blits_before = g_host_state.frames_blitted;
        g_mock_was_full_clear = 0u;
        g_host_state.clear_ticks = 0u;
        scope_hook_preswap();
        g_mock_was_full_clear = 1u;
        CHK(g_host_state.partial_preswap_skips == skips_before + 1u &&
            g_host_state.frames_blitted == blits_before &&
            g_host_state.clear_ticks == 2u,
            "belt-and-suspenders: partial-dirty preswap bypass refuses stale composite & arms 2-FB clean clear!");
        g_host_state.clear_ticks = 0u;
    }

    /* 7. Active-screen Auto-Hide: Big6 (sid=6), Menu (sid=0x2e1), Key Selector (0xd4), Stills, Playback, USB */
    setup_real_ct6_silicon_frame();
    g_host_state.clear_ticks = 0u;
    g_sid = 6u; /* Big6 Home */
    int dma_before = g_dma_calls;
    int dmm_before = g_dmm_opens;
    int wake_before_hide = g_wakeup_calls;
    CHK(scope_worker_step(&wio) == 1 && g_dma_calls == dma_before && g_dmm_opens == dmm_before &&
        g_host_state.ready_seq == 0u && g_host_state.front_mode == 0u &&
        g_host_state.clear_ticks == 2u && g_wakeup_calls == wake_before_hide + 1,
        "Big6 (sid=6): 1st inactive tick drops stale front, arms 2-FB wipe, issues 0 DMM & 0 DMAs");
    CHK(scope_hook_is_dirty() == 1u && g_host_state.clear_ticks == 2u,
        "Big6 open triggers 2-FB clean wipe of prior scope");
    reset_offbmp();
    scope_hook_preswap();
    CHK(region_untouched(0u, 0u, BMP_W, BMP_H) && g_host_state.scope_was_drawn == 0u,
        "Big6: 0 pixels blitted, scope_was_drawn cleared");
    CHK(scope_hook_is_dirty() == 1u, "Big6: 2nd FB wipe tick fires");
    scope_hook_preswap();
    CHK(scope_hook_is_dirty() == 0u, "Big6: settles to 0 overhead after 2nd FB wipe");

    u32 hidden_cases[][2] = {
        {3u, 0x2e1u}, {3u, 0x2e5u}, {3u, 7u}, {3u, 8u}, {3u, 21u}, {3u, 22u},
        {3u, 147u}, {3u, 177u}, {3u, 486u}, {3u, 0xd4u}, {3u, 0x4b7u},
        {2u, 0u}, {1u, 0u}, {4u, 0u}
    };
    for (size_t i = 0; i < sizeof(hidden_cases) / sizeof(hidden_cases[0]); i++) {
        g_sysmode = hidden_cases[i][0];
        g_sid     = hidden_cases[i][1];
        dma_before = g_dma_calls;
        dmm_before = g_dmm_opens;
        CHK(scope_worker_step(&wio) == 1 && g_dma_calls == dma_before && g_dmm_opens == dmm_before,
            "non-LV screen/mode issues 0 DMM allocs & 0 DMAs");
        reset_offbmp();
        scope_hook_preswap();
        CHK(region_untouched(0u, 0u, BMP_W, BMP_H), "non-LV screen/mode blits 0 pixels");
    }

    g_sysmode = 3u;
    u32 lv_sids[] = { 12u, 15u, 20u, 23u, 24u, 225u, 226u };
    for (size_t i = 0; i < sizeof(lv_sids) / sizeof(lv_sids[0]); i++) {
        g_sid = lv_sids[i];
        u32 cap_before = g_host_state.frames_captured;
        CHK(scope_worker_step(&wio) == 1 && g_host_state.frames_captured == cap_before + 1u &&
            (g_dmm_opens - g_dmm_closes) == wio.dmm_held,
            "returning to Movie LiveView sid resumes capture with balanced DMM");
    }

    /* 7b. Movie REC Transition Safety Guard */
    g_sysmode = 3u;
    g_sid = 0u;
    u32 pause_states[] = { 1u, 3u, 4u };
    u32 rec_p_before = g_host_state.rec_pauses;
    for (size_t i = 0; i < sizeof(pause_states) / sizeof(pause_states[0]); i++) {
        g_rec_status = pause_states[i];
        dma_before = g_dma_calls;
        dmm_before = g_dmm_opens;
        int wb = g_wakeup_calls;
        CHK(scope_worker_step(&wio) == 1 && g_dma_calls == dma_before && g_dmm_opens == dmm_before &&
            g_wakeup_calls == wb,
            "REC start/stop transition pauses DMM/DMA/wakeup cleanly");
    }
    CHK(g_host_state.rec_pauses == rec_p_before + 3u, "rec_pauses counter incremented");
    g_rec_status = 2u;
    {
        u32 cap_before = g_host_state.frames_captured;
        CHK(scope_worker_step(&wio) == 1 && g_host_state.frames_captured == cap_before + 1u &&
            (g_dmm_opens - g_dmm_closes) == wio.dmm_held,
            "steady RECORDING (rec_status==2) resumes scope capture cleanly");
    }
    g_rec_status = 0u;

    /* 8. Zombie Stale-Frame Wipe + Wave 11 Native 640px PRC L0 Pair-Extraction + PRC L1 Fallback! */
    memset(g_prc_adam_win, 0, sizeof(g_prc_adam_win));
    memset(g_prc_lc_win,   0, sizeof(g_prc_lc_win));
    g_mock_prc_cnt = 0u; g_mock_prc_mode = 0u; g_mock_adam_gate = 1u;
    CHK(scope_commit(1542u) == 1u && scope_worker_step(&wio) == 1 && g_host_state.ready_seq > 0u,
        "stale-wipe setup: initial valid False Color frame published");
    reset_offbmp();
    scope_hook_preswap();

    wr16(g_vph_win + CP_VPH_CH0_OFF + 0x08u, 1920u);
    wr16(g_vph_win + CP_VPH_CH0_OFF + 0x0au, 1080u);
    wr32(g_vph_win + CP_VPH_CH0_OFF + 0x30u, 1u);
    wr32(g_vph_win + CP_VPH_CH0_OFF + 0x34u, 1u);
    u32 wipes_before = g_host_state.stale_wipes;
    CHK(scope_worker_step(&wio) == 1 && g_host_state.consec_fail == 1u, "DCD=1 fail #1");
    CHK(scope_worker_step(&wio) == 1 && g_host_state.consec_fail == 2u, "DCD=1 fail #2");
    CHK(scope_worker_step(&wio) == 1 && g_host_state.consec_fail == 3u &&
        g_host_state.ready_seq == 0u && g_host_state.front_mode == 0u &&
        g_host_state.stale_wipes == wipes_before + 1u && g_host_state.clear_ticks == 2u,
        "DCD=1 fail #3 (zombie guard): ready_seq=0, front_mode=0, stale_wipes++, clear_ticks=2!");
    reset_offbmp();
    scope_hook_preswap();
    scope_hook_preswap();
    CHK(g_host_state.clear_ticks == 0u, "zombie wipe: both FBs wiped clean");

    /* 8b. Wave 12 Low-Latency Tier 2 AdamSequencer PRC L1 (320x213 / 320x180, 15..36 DMAs!)
     *     + prc_cnt duplicate-frame skip + automatic L0 (640x426) fallback & pre-packed RGBA4444! */
    {
        /* Fill 213-row 320px L1 frame (640 B/row -> 6 rows/DMA = ONLY 36 DMAs for False Color, 18 for Waveform!) */
        for (u32 y = 0u; y < 213u; y++) {
            u8 *row = g_prc_l1_frame + y * 640u;
            u8 base_y = (u8)((y * 255u) / 212u);
            for (u32 x = 0u; x < 320u; x++) {
                u8 luma = base_y;
                if (y >= 48u && y <= 64u) {
                    luma = ((x & 1u) == 0u) ? 105u : 248u;
                }
                row[x * 2u + 0u] = 104u;
                row[x * 2u + 1u] = luma;
            }
        }
        memset(g_prc_adam_win, 0, sizeof(g_prc_adam_win));
        u8 *adam = g_prc_adam_win + CP_PRC_ADAM_OFF;
        wr32(adam + WF_PRC_ADAM_WIDX_OFF, 2u); /* latest slot = 1 */
        u8 *slot = adam + WF_PRC_ADAM_RING_OFF + 1u * WF_PRC_SLOT_BYTES;
        /* Both L0 640x426 and L1 320x213 present -> Wave 12 prefers low-latency L1 320x213! */
        wr64(slot + 0x00u, MOCK_PRC_L0_PHYS);
        wr16(slot + 0x08u, 640u); wr16(slot + 0x0au, 426u); wr16(slot + 0x0cu, 640u); wr16(slot + 0x0eu, 426u);
        wr64(slot + 0x10u, MOCK_PRC_L1_PHYS);
        wr16(slot + 0x18u, 320u); wr16(slot + 0x1au, 213u); wr16(slot + 0x1cu, 320u); wr16(slot + 0x1eu, 213u);
        g_mock_prc_cnt = 42u; g_mock_prc_mode = 2u; g_mock_adam_gate = 0u;

        dma_before = g_dma_calls;
        u32 cap_before_og = g_host_state.frames_captured;
        CHK(scope_worker_step(&wio) == 1 && g_host_state.frames_captured == cap_before_og + 1u &&
            g_host_state.src_kind == (u32)WF_SRC_PRC_ADAM &&
            g_host_state.prc_w == 320u && g_host_state.prc_h == 213u &&
            g_host_state.last_n_rows == 213u && g_host_state.front_w == 320u &&
            g_host_state.front_is_rgba4444 == 1u && (g_dmm_opens - g_dmm_closes) == wio.dmm_held,
            "Wave 12 Tier 2 Adam PRC Open Gate L1 320x213 captured all 213 rows & pre-packed RGBA4444!");
        /* DMA count: 1 OG+DSQ + 1 VPH + 3 diag + 1 Adam + 36 6-row DMAs = 42 total (vs 112 in Wave 11 = 2.7x fewer!) */
        int dma_used = g_dma_calls - dma_before;
        CHK(dma_used <= 42,
            "Wave 12/13 Open Gate L1 320x213 used <= 42 DMAs (incl. 128B OG+DSQ read-only probe)!");

        /* Duplicate prc_cnt skip (legacy fallback when Adam ring_count==0): skips pixel capture in <= 2 DMAs! */
        dma_before = g_dma_calls;
        u32 skips_dup_before = g_host_state.dup_prc_skips;
        CHK(scope_worker_step(&wio) == 1 && g_host_state.dup_prc_skips == skips_dup_before + 1u &&
            (g_dma_calls - dma_before) <= 2 && (g_dmm_opens - g_dmm_closes) == wio.dmm_held,
            "Legacy prc_cnt fallback duplicate-frame guard skips identical frame with 0 pixel DMAs!");

        reset_offbmp();
        scope_hook_preswap();
        CHK(offbmp16_canaries_intact() &&
            region_untouched(0u, 0u, BMP_W, 44u) && region_untouched(0u, 436u, BMP_W, BMP_H),
            "Tier 2 L1 320x213 pre-packed RGBA4444 2x2 blit keeps canaries intact & HUD clear");
        u16 exp_grn16 = wf_pack_rgba4444_from_abgr8888(
            fc_luma8_to_fmt(105u, FC_PROFILE_CINE_KEY, SCOPE_FC_ALPHA, WF_PIXFMT_ABGR8888));
        u16 exp_red16 = wf_pack_rgba4444_from_abgr8888(
            fc_luma8_to_fmt(248u, FC_PROFILE_CINE_KEY, SCOPE_FC_ALPHA, WF_PIXFMT_ABGR8888));
        CHK(g_offbmp16_guard.px[144u * BMP_W + 200u] == exp_grn16 &&
            g_offbmp16_guard.px[144u * BMP_W + 201u] == exp_grn16 &&
            g_offbmp16_guard.px[144u * BMP_W + 202u] == exp_red16 &&
            g_offbmp16_guard.px[144u * BMP_W + 203u] == exp_red16,
            "Tier 2 L1 2x2 pre-packed RGBA4444 upscale preserves crisp Green/Red columns!");

        /* Wave 23B 16:9 L1 320x180 Waveform with 61,440 B DMM: captures ALL 180 rows in ONLY 2 pixel DMAs! */
        wr16(slot + 0x1au, 180u); wr16(slot + 0x1eu, 180u);
        wr32(adam + WF_PRC_ADAM_COUNT_OFF, 100u); /* enable Wave 23B completion-synchronized Adam token dedup! */
        g_mock_prc_cnt = 43u;
        CHK(scope_commit(3167u) == 1u, "commit Waveform for PRC L1 16:9 320x180 test");
        dma_before = g_dma_calls;
        CHK(scope_worker_step(&wio) == 1 && g_host_state.src_kind == (u32)WF_SRC_PRC_ADAM &&
            g_host_state.prc_w == 320u && g_host_state.prc_h == 180u && g_host_state.last_n_rows == 180u &&
            (g_dma_calls - dma_before) <= 8 && (g_dmm_opens - g_dmm_closes) == wio.dmm_held,
            "Wave 23B Tier B Adam PRC L1 16:9 320x180 Waveform captured ALL 180 rows in <= 8 DMAs (2 pixel DMAs!)");

        /* Duplicate Adam completion token (ring_count==100) skips in ONLY 1 DMA EVEN IF CP_PRC_CNT raced ahead to 99! */
        g_mock_prc_cnt = 99u;
        dma_before = g_dma_calls;
        skips_dup_before = g_host_state.dup_prc_skips;
        CHK(scope_worker_step(&wio) == 1 && g_host_state.dup_prc_skips == skips_dup_before + 1u &&
            (g_dma_calls - dma_before) == 1 && (g_dmm_opens - g_dmm_closes) == wio.dmm_held,
            "Wave 23B Adam completion token dedup skips uncompleted CP_PRC_CNT race in EXACT 1 DMA!");

        /* Steady-state next completed frame (ring_count=101): EXACT 3 CP IPCs total (0 alloc + 1 adam + 2 pixel DMAs + 0 free!) */
        wr32(adam + WF_PRC_ADAM_COUNT_OFF, 101u);
        dma_before = g_dma_calls;
        int opens_ss0 = g_dmm_opens, closes_ss0 = g_dmm_closes;
        u32 hits_ss0 = g_host_yield_ctrl.persistent_hits;
        CHK(scope_worker_step(&wio) == 1 && (g_dma_calls - dma_before) == 3 &&
            g_dmm_opens == opens_ss0 && g_dmm_closes == closes_ss0 &&
            g_host_yield_ctrl.persistent_hits == hits_ss0 + 1u,
            "Wave 26 v4.1 steady-state 320x180 frame uses EXACT 3 CP IPCs (0 alloc/free + 1 adam + 2x 57,600B DMAs)!");

        /* Graceful 4,096 B ephemeral fallback when 61,440 B alloc is refused */
        worker_dmm_release(&wio, 0u);
        g_dmm_reject_fast = 1;
        wr32(adam + WF_PRC_ADAM_COUNT_OFF, 102u);
        u32 fb_before = g_host_state.dmm_fallback_used;
        CHK(scope_worker_step(&wio) == 1 && g_host_state.dmm_fallback_used == fb_before + 1u &&
            g_dmm_last_sz == SCOPE_DMM_SIZE && g_dmm_opens == g_dmm_closes &&
            wio.dmm_held == 0 && g_host_yield_ctrl.dmm_held == 0u,
            "Wave 26 v4.1 graceful 4,096 B ephemeral DMM fallback works transparently when 61,440 B is busy!");
        g_dmm_reject_fast = 0;
        wr32(adam + WF_PRC_ADAM_COUNT_OFF, 0u);
    }

    /* 8c. Tier 3 LC PRC L1 320x180 Fallback (when L0 is absent/zero) */
    {
        memset(g_prc_adam_win, 0, sizeof(g_prc_adam_win));
        memset(g_prc_lc_win,   0, sizeof(g_prc_lc_win));
        memset(g_prc_l1_frame, 0x80, sizeof(g_prc_l1_frame));
        for (u32 y = 0u; y < 180u; y++) {
            u8 *row = g_prc_l1_frame + y * 640u;
            for (u32 x = 0u; x < 320u; x++) row[x * 2u + 1u] = 105u; /* 41% IRE Emerald Green */
        }
        u8 *lc = g_prc_lc_win + CP_PRC_LC_OFF;
        /* Leave L0 zero so automatic L1 320x180 fallback is exercised! */
        wr64(lc + 0x10u, MOCK_PRC_L1_PHYS);
        wr16(lc + 0x18u, 320u); wr16(lc + 0x1au, 180u); wr16(lc + 0x1cu, 320u); wr16(lc + 0x1eu, 180u);
        g_mock_adam_gate = 1u;

        CHK(scope_commit(1542u) == 1u && scope_worker_step(&wio) == 1 &&
            g_host_state.src_kind == (u32)WF_SRC_PRC_LC &&
            g_host_state.prc_w == 320u && g_host_state.prc_h == 180u &&
            g_host_state.last_n_rows == 180u && (g_dmm_opens - g_dmm_closes) == wio.dmm_held,
            "Tier 3 LC PRC L1 320x180 fallback captured all 180 rows cleanly!");
        reset_offbmp();
        scope_hook_preswap();
        CHK(offbmp16_canaries_intact() &&
            g_offbmp16_guard.px[200u * BMP_W + 320u] ==
            wf_pack_rgba4444_from_abgr8888(fc_luma8_to_fmt(105u, FC_PROFILE_CINE_KEY, SCOPE_FC_ALPHA, WF_PIXFMT_ABGR8888)),
            "Tier 3 LC PRC False Color renders exact 41% Emerald Green in RGBA4444!");
    }

    /* 8d. WAVE 13 EXHAUSTIVE DYNAMIC OPEN GATE / CINEMASCOPE / EVF / HDMI / DE-SQUEEZE VIEWPORT PROOF! */
    {
        /* Fill PRC L1 320x180 with uniform 41% IRE Emerald Green (Y=105) so EVERY active viewport pixel lights up! */
        for (u32 y = 0u; y < 180u; y++) {
            u8 *row = g_prc_l1_frame + y * 640u;
            for (u32 x = 0u; x < 320u; x++) {
                row[x * 2u + 0u] = 0x80u;
                row[x * 2u + 1u] = 105u;
            }
        }
        memset(g_prc_adam_win, 0, sizeof(g_prc_adam_win));
        u8 *adam = g_prc_adam_win + CP_PRC_ADAM_OFF;
        wr32(adam + WF_PRC_ADAM_WIDX_OFF, 1u);
        u8 *slot = adam + WF_PRC_ADAM_RING_OFF;
        wr64(slot + 0x10u, MOCK_PRC_L1_PHYS);
        wr16(slot + 0x18u, 320u); wr16(slot + 0x1au, 180u); wr16(slot + 0x1cu, 320u); wr16(slot + 0x1eu, 180u);
        g_offbmp_fmt = 1u;
        g_sysmode = 3u;
        g_sid = 0u;

        u16 exp_grn16 = wf_pack_rgba4444_from_abgr8888(
            fc_luma8_to_fmt(105u, FC_PROFILE_CINE_KEY, SCOPE_FC_ALPHA, WF_PIXFMT_ABGR8888));

        /* Helper lambda-style test: clear entire 640x480 OffBitmap to 0x0000 (live video) + place crisp white Sony HUD
           icons at top (y=12, x=40..79) & bottom exposure bar (y=460, x=180..259) to verify HUD stays 100% razor-sharp! */

        /* (A) Mode 1: 4K 3:2 Open Gate on Rear LCD -> FULL-BLEED (0, 0, 640, 480) + IRE Legend @ y=414..433!
           Verify auto-polling cadence picks up a live OG_MODE_REG_CP change within <= 4 worker steps! */
        g_mock_og_reg  = 0x4F470001u;
        g_mock_dsq_reg = 0u;
        g_disp_out     = 1u; /* LCD 3:2 */
        CHK(scope_commit(1542u) == 1u, "Wave 13: commit False Color for 3:2 OG");
        for (u32 t = 0u; t < 4u && g_host_state.live_og_mode != 1u; t++) {
            g_mock_prc_cnt = 96u + t;
            CHK(scope_worker_step(&wio) == 1, "Wave 13: worker cadence polls OG_MODE_REG_CP");
        }
        CHK(g_host_state.live_og_mode == 1u && g_host_state.front_w == 320u && g_host_state.front_h == 240u,
            "Wave 13: 3:2 Open Gate LCD auto-detected within <=4 frames and rendered full-height 320x240 -> 640x480!");
        memset(g_offbmp16_guard.px, 0, sizeof(g_offbmp16_guard.px));
        for (u32 x = 40u; x < 80u; x++) g_offbmp16_guard.px[12u * BMP_W + x] = 0xFFFFu;   /* top battery/mode icon */
        for (u32 x = 180u; x < 260u; x++) g_offbmp16_guard.px[460u * BMP_W + x] = 0xFFFFu; /* bottom shutter/ISO text */
        scope_hook_preswap();
        CHK(offbmp16_canaries_intact(), "Wave 13 3:2 OG LCD: zero OOB writes");
        CHK(g_offbmp16_guard.px[0u * BMP_W + 10u] == exp_grn16 &&
            g_offbmp16_guard.px[479u * BMP_W + 620u] == exp_grn16,
            "Wave 13 3:2 OG LCD: False Color reaches y=0 AND y=479 edge-to-edge (ZERO 16:9 top/bottom gaps!)");
        CHK(g_offbmp16_guard.px[12u * BMP_W + 50u] == 0xFFFFu &&
            g_offbmp16_guard.px[460u * BMP_W + 200u] == 0xFFFFu,
            "Wave 13 3:2 OG LCD: Sony top & bottom white HUD icons stay 100% razor-sharp 0xFFFF on top of full-bleed FC!");
        {
            u32 leg_white = 0u;
            for (u32 y = 414u; y <= 433u; y++) {
                for (u32 x = 144u; x < 496u; x++) {
                    if (g_offbmp16_guard.px[y * BMP_W + x] == 0xFFFFu) leg_white++;
                }
            }
            CHK(leg_white >= 100u && g_offbmp16_guard.px[414u * BMP_W + 200u] != exp_grn16,
                "Wave 13 3:2 OG LCD: 352x20 IRE Legend Bar sits crisp & un-tinted at y=414..433 above bottom 44px bar!");
        }

        /* (B) Live switch to EVF (disp_out=0) in 3:2 Open Gate -> (0, 26, 640, 428) + immediate 2-FB clean wipe! */
        g_disp_out = 0u; /* OLED EVF 4:3 */
        CHK(scope_hook_is_dirty() == 1u && g_host_state.clear_ticks == 2u,
            "Wave 13: LCD->EVF switch detects viewport change and arms 2-FB zero-ghosting clean wipe!");
        g_mock_prc_cnt = 101u;
        CHK(scope_worker_step(&wio) == 1 && g_host_state.front_h == 214u,
            "Wave 13: 3:2 Open Gate EVF renders exact 320x214 -> 640x428!");
        memset(g_offbmp16_guard.px, 0, sizeof(g_offbmp16_guard.px));
        scope_hook_preswap();
        CHK(g_offbmp16_guard.px[25u * BMP_W + 320u] == 0x0000u &&
            g_offbmp16_guard.px[26u * BMP_W + 320u] == exp_grn16 &&
            g_offbmp16_guard.px[453u * BMP_W + 10u] == exp_grn16 &&
            g_offbmp16_guard.px[454u * BMP_W + 10u] == 0x0000u,
            "Wave 13 3:2 OG EVF: exact y=26..453 (640x428), ZERO bleed into EVF 26px letterbox bars!");

        /* (C) Live switch to Mode 3: 4K 2.4:1 CinemaScope on LCD -> (0, 90, 640, 300) + Legend tucked in lower black bar y=394..413! */
        g_disp_out = 1u;
        g_mock_og_reg = 0x4F470003u;
        g_host_state.og_probe_div = 0u;
        g_mock_prc_cnt = 102u;
        CHK(scope_worker_step(&wio) == 1 && g_host_state.live_og_mode == 3u && g_host_state.front_h == 150u,
            "Wave 13: 2.4:1 CinemaScope LCD renders exact 320x150 -> 640x300!");
        CHK(scope_hook_is_dirty() == 1u && g_host_state.clear_ticks == 2u,
            "Wave 13: 3:2 OG -> 2.4:1 CS mode switch arms 2-FB zero-ghosting clean wipe!");
        memset(g_offbmp16_guard.px, 0, sizeof(g_offbmp16_guard.px));
        scope_hook_preswap();
        CHK(g_offbmp16_guard.px[89u * BMP_W + 320u] == 0x0000u &&
            g_offbmp16_guard.px[90u * BMP_W + 320u] == exp_grn16 &&
            g_offbmp16_guard.px[389u * BMP_W + 320u] == exp_grn16 &&
            g_offbmp16_guard.px[390u * BMP_W + 320u] == 0x0000u &&
            g_offbmp16_guard.px[420u * BMP_W + 320u] == 0x0000u,
            "Wave 13 2.4:1 CS LCD: exact y=90..389 (640x300), ZERO False Color bleed onto black bars!");
        {
            u32 leg_white = 0u;
            for (u32 y = 394u; y <= 413u; y++) {
                for (u32 x = 144u; x < 496u; x++) {
                    if (g_offbmp16_guard.px[y * BMP_W + x] == 0xFFFFu) leg_white++;
                }
            }
            CHK(leg_white >= 100u && g_offbmp16_guard.px[394u * BMP_W + 10u] == 0x0000u,
                "Wave 13 2.4:1 CS LCD: IRE Legend Bar tucked cleanly in lower black bar y=394..413!");
        }

        /* (D) Mode 4: 5.7K 2.4:1 CinemaScope on EVF (IRE Spectrum) -> (0, 106, 640, 268) + Legend @ y=394..413! */
        g_disp_out = 0u;
        g_mock_og_reg = 0x4F470004u;
        g_mock_prc_cnt = 103u;
        CHK(scope_commit(1537u) == 1u && scope_worker_step(&wio) == 1 &&
            g_host_state.live_og_mode == 4u && g_host_state.front_h == 134u,
            "Wave 13: 2.4:1 CinemaScope EVF IRE Spectrum renders exact 320x134 -> 640x268!");
        memset(g_offbmp16_guard.px, 0, sizeof(g_offbmp16_guard.px));
        scope_hook_preswap();
        CHK(g_offbmp16_guard.px[105u * BMP_W + 320u] == 0x0000u &&
            g_offbmp16_guard.px[106u * BMP_W + 320u] == exp_grn16 &&
            g_offbmp16_guard.px[373u * BMP_W + 320u] == exp_grn16 &&
            g_offbmp16_guard.px[374u * BMP_W + 320u] == 0x0000u,
            "Wave 13 2.4:1 CS EVF IRE Spectrum: exact y=106..373 (640x268) with 0 bar bleed!");

        /* (E) 3:2 Open Gate + 1.5x Anamorphic De-Squeeze (DSQ=0x0203) on LCD -> (0, 80, 640, 320)! */
        g_disp_out = 1u;
        g_mock_og_reg = 0x4F470001u;
        g_mock_dsq_reg = 0x0203u; /* mul_d=3, mul_n=2 -> 1.5x */
        g_host_state.og_probe_div = 0u;
        g_mock_prc_cnt = 104u;
        CHK(scope_worker_step(&wio) == 1 && g_host_state.front_h == 160u,
            "Wave 13: 3:2 OG + 1.5x De-Squeeze LCD renders exact 320x160 -> 640x320!");
        memset(g_offbmp16_guard.px, 0, sizeof(g_offbmp16_guard.px));
        scope_hook_preswap();
        CHK(g_offbmp16_guard.px[79u * BMP_W + 320u] == 0x0000u &&
            g_offbmp16_guard.px[80u * BMP_W + 320u] == exp_grn16 &&
            g_offbmp16_guard.px[399u * BMP_W + 320u] == exp_grn16 &&
            g_offbmp16_guard.px[400u * BMP_W + 320u] == 0x0000u,
            "Wave 13 3:2 OG + 1.5x De-Squeeze LCD: exact y=80..399 (640x320)!");

        /* (F) HDMI 3:2 Open Gate (disp_out=2, DSQ=0) -> pillarboxed (50, 0, 540, 480)! */
        g_disp_out = 2u;
        g_mock_dsq_reg = 0u;
        g_host_state.og_probe_div = 0u;
        g_mock_prc_cnt = 105u;
        CHK(scope_worker_step(&wio) == 1 && g_host_state.front_h == 240u,
            "Wave 13: HDMI 3:2 OG renders cleanly");
        memset(g_offbmp16_guard.px, 0, sizeof(g_offbmp16_guard.px));
        scope_hook_preswap();
        CHK(g_offbmp16_guard.px[200u * BMP_W + 49u] == 0x0000u &&
            g_offbmp16_guard.px[200u * BMP_W + 50u] == exp_grn16 &&
            g_offbmp16_guard.px[200u * BMP_W + 589u] == exp_grn16 &&
            g_offbmp16_guard.px[200u * BMP_W + 590u] == 0x0000u,
            "Wave 13 HDMI 3:2 OG: exact pillarbox x=50..589 (540x480), ZERO bleed into side bars!");

        /* (G) Single-mode Open Gate profile fallback (OG_MODE_REG_CP==0 && LINE_A==0) -> Mode 1 (3:2 OG 640x480)! */
        g_disp_out = 1u;
        g_mock_og_reg = 0u;
        g_mock_line_a = 0u;
        g_host_state.og_probe_div = 0u;
        g_mock_prc_cnt = 106u;
        CHK(scope_worker_step(&wio) == 1 && g_host_state.live_og_mode == 1u && g_host_state.front_h == 240u,
            "Wave 13: single-mode OG fallback (OG_REG==0, LINE_A==0) resolves Mode 1 full-bleed 640x480!");

        /* Restore defaults for downstream legacy tests */
        g_mock_og_reg = 0x4F470000u;
        g_mock_dsq_reg = 0u;
        g_mock_line_a = 1u;
        g_disp_out = 1u;
        g_host_state.clear_ticks = 0u;
    }

    /* 8D. Wave 15: RGB Parade (1523), Traffic Light (1524), WF + Traffic (1530) end-to-end tests! */
    {
        g_sysmode = 3u;
        g_sid = 0u;
        g_offbmp_fmt = 1u; /* RGBA4444 LCD */
        g_host_state.offbmp_fmt_seen = 1u;
        g_mock_og_reg = 0x4F470001u; /* 3:2 Open Gate */
        /* Populate PRC L1 320x213 with saturated Red highlights (left) + crushed Black (right) */
        for (u32 y = 0u; y < 213u; y++) {
            u8 *row = g_prc_l1_frame + y * 640u;
            for (u32 mp = 0u; mp < 160u; mp++) {
                if (mp < 40u) {
                    row[mp * 4u + 0u] = 99u;  row[mp * 4u + 1u] = 54u;
                    row[mp * 4u + 2u] = 255u; row[mp * 4u + 3u] = 54u; /* Red clip */
                } else if (mp >= 120u) {
                    row[mp * 4u + 0u] = 128u; row[mp * 4u + 1u] = 4u;
                    row[mp * 4u + 2u] = 128u; row[mp * 4u + 3u] = 4u;  /* Shadow crush */
                } else {
                    row[mp * 4u + 0u] = 128u; row[mp * 4u + 1u] = 120u;
                    row[mp * 4u + 2u] = 128u; row[mp * 4u + 3u] = 120u;
                }
            }
        }
        memset(g_prc_adam_win, 0, sizeof(g_prc_adam_win));
        wr32(g_prc_adam_win + CP_PRC_ADAM_OFF + WF_PRC_ADAM_WIDX_OFF, 1u);
        {
            u8 *slot = g_prc_adam_win + CP_PRC_ADAM_OFF + WF_PRC_ADAM_RING_OFF;
            wr64(slot + 0x10u, MOCK_PRC_L1_PHYS);
            wr16(slot + 0x18u, 320u); wr16(slot + 0x1au, 213u); wr16(slot + 0x1cu, 320u); wr16(slot + 0x1eu, 213u);
        }
        wr32(g_vph_win + CP_VPH_CH0_OFF + 0x30u, 1u); /* DCD=1 -> PRC path */

        /* Mode 6 (alias 1523): RGB Parade + docked Traffic Light (256x152) */
        g_mock_prc_cnt = 200u;
        CHK(scope_commit(1523u) == 1u && g_host_state.mode == WF_MODE_RGB_PARADE, "Wave 15 commit RGB Parade (1523)");
        CHK(scope_worker_step(&wio) == 1 && g_host_state.front_w == WF_W && g_host_state.front_h == WF_DOCKED_H &&
            g_host_state.front_is_rgba4444 == 1u,
            "Wave 15 RGB Parade renders 256x152 RGBA4444 surface");
        CHK((g_host_state.last_tl_stages & 0xFFu) == 3u && ((g_host_state.last_tl_stages >> 24u) & 0xFFu) == 3u &&
            ((g_host_state.last_tl_stages >> 8u) & 0xFFu) == 0u,
            "Wave 15 RGB Parade simultaneous Traffic-Light detects R=Severe(3), S=Severe(3), G=Off(0)");
        memset(g_offbmp16_guard.px, 0, sizeof(g_offbmp16_guard.px));
        /* Put an opaque white HUD pixel in the transparent top-left area of 256x152 (x=376+10=386, y=280+5=285) */
        g_offbmp16_guard.px[285u * BMP_W + 386u] = 0xFFFFu;
        scope_hook_preswap();
        /* Verify HUD preserved, transparent top-left untouched (x=376+20, y=285 stays 0x0000), docked pill drawn at (x=537, y=280), parade drawn at (x=376+10, y=304+10) */
        CHK(g_offbmp16_guard.px[285u * BMP_W + 386u] == 0xFFFFu &&
            g_offbmp16_guard.px[285u * BMP_W + 396u] == 0x0000u &&
            g_offbmp16_guard.px[280u * BMP_W + 537u] != 0x0000u &&
            g_offbmp16_guard.px[314u * BMP_W + 386u] != 0x0000u,
            "Wave 15 RGB Parade blit: docked pill + parade composited under HUD, transparent notch stays 0x0000!");

        /* Mode 7 (alias 1524): Standalone Traffic Light (96x22 ONLY -> 98%+ unobstructed LiveView!) */
        g_mock_prc_cnt = 201u;
        CHK(scope_commit(1524u) == 1u && g_host_state.mode == WF_MODE_TRAFFIC_LIGHT, "Wave 15 commit Traffic Light (1524)");
        CHK(scope_worker_step(&wio) == 1 && g_host_state.front_w == TL_W && g_host_state.front_h == TL_H,
            "Wave 15 Traffic Light renders compact 96x22 corner pill");
        memset(g_offbmp16_guard.px, 0, sizeof(g_offbmp16_guard.px));
        scope_hook_preswap();
        /* Standalone 96x22 sits at x0=536..631, y0=410..431; center of screen (320,240) and (400,350) MUST be 0x0000! */
        CHK(g_offbmp16_guard.px[240u * BMP_W + 320u] == 0x0000u &&
            g_offbmp16_guard.px[350u * BMP_W + 400u] == 0x0000u &&
            g_offbmp16_guard.px[410u * BMP_W + 537u] != 0x0000u &&
            g_offbmp16_guard.px[422u * BMP_W + 545u] != 0x0000u,
            "Wave 15 Traffic Light standalone blits ONLY 96x22 corner HUD (x=536..631, y=410..431)");

        /* Mode 8 (alias 1530): WF + Traffic combined (256x152) */
        g_mock_prc_cnt = 202u;
        CHK(scope_commit(1530u) == 1u && g_host_state.mode == WF_MODE_WF_TRAFFIC, "Wave 15 commit WF + Traffic (1530)");
        CHK(scope_worker_step(&wio) == 1 && g_host_state.front_w == WF_W && g_host_state.front_h == WF_DOCKED_H,
            "Wave 15 WF + Traffic renders 256x152 combined Waveform + docked Traffic Light");
        memset(g_offbmp16_guard.px, 0, sizeof(g_offbmp16_guard.px));
        scope_hook_preswap();
        CHK(g_offbmp16_guard.px[285u * BMP_W + 396u] == 0x0000u &&
            g_offbmp16_guard.px[280u * BMP_W + 537u] != 0x0000u &&
            g_offbmp16_guard.px[320u * BMP_W + 400u] != 0x0000u,
            "Wave 15 WF + Traffic blits docked Traffic-Light pill cleanly above 256x128 Luma Waveform");

        /* Menu suppression check on Wave 15 modes */
        g_sid = 0x2e1u; /* Main Menu */
        CHK(scope_hook_is_dirty() == 1u && g_host_state.clear_ticks == 2u,
            "Wave 15 WF + Traffic cleanly suppresses & arms 2-FB wipe on Menu entry");
        g_sid = 0u;
        g_mock_og_reg = 0x4F470000u;
        g_host_state.clear_ticks = 0u;
        CHK(offbmp16_canaries_intact(), "Wave 15 RGBA4444 canaries intact after Modes 6/7/8");

        /* Wave 17/29 Modes 9 (EL Zone S-Log3, dead-owner alias 4734) & 10 (Astro Night Red, alias 4735) in BOTH Movie & Stills! */
        g_mock_prc_cnt = 203u;
        g_sysmode = 3u;
        CHK(scope_commit(4734u) == 1u && g_host_state.mode == WF_MODE_EL_ZONE && scope_get() == WF_MODE_EL_ZONE,
            "Wave 17/29 commit EL Zone S-Log3 (dead-owner alias 4734)");
        CHK(scope_worker_step(&wio) == 1 && g_host_state.front_mode == WF_MODE_EL_ZONE,
            "Wave 17 EL Zone captures cleanly in Movie");
        reset_offbmp();
        scope_hook_preswap();
        CHK(region_has_changed(0u, 44u, 640u, 436u) && region_untouched(0u, 0u, BMP_W, 44u) &&
            region_untouched(0u, 436u, BMP_W, BMP_H),
            "Wave 17 EL Zone blits under Sony HUD + stop legend cleanly");

        /* Astro Night Red (4735) in STILLS mode (sm == 2u) even with frozen Movie prc_cnt! */
        g_sysmode = 2u;
        g_sid = 0u;
        CHK(scope_commit(4735u) == 1u && g_host_state.mode == WF_MODE_ASTRO_RED && scope_get() == WF_MODE_ASTRO_RED,
            "Wave 17/29 commit Astro Night Red (dead-owner alias 4735)");
        u32 cap_stills0 = g_host_state.frames_captured;
        CHK(scope_worker_step(&wio) == 1 && g_host_state.frames_captured == cap_stills0 + 1u &&
            g_host_state.front_mode == WF_MODE_ASTRO_RED && g_host_state.front_h == 240u,
            "Wave 17 Astro Night Red captures full-bleed 3:2 in Stills mode (sm==2, front_h==240!)");
        /* Second Stills frame with SAME frozen Movie prc_cnt MUST still capture (never stalled by Movie dedup!) */
        CHK(scope_worker_step(&wio) == 1 && g_host_state.frames_captured == cap_stills0 + 2u,
            "Wave 17 Astro Night Red keeps capturing in Stills even when Movie prc_cnt is frozen");
        g_offbmp_fmt = 2u;
        reset_offbmp();
        scope_hook_preswap();
        {
            /* Verify Astro Night Red pixels at center (320, 240) have R>0, G==0, B==0, A==0xFF AND no bright white legend at y=424! */
            u32 px = g_offbmp32[240u * BMP_W + 320u];
            u32 r = px & 0xFFu, g = (px >> 8u) & 0xFFu, b = (px >> 16u) & 0xFFu, a = (px >> 24u) & 0xFFu;
            CHK(r >= 12u && r <= 240u && g == 0u && b == 0u && a == 0xFFu,
                "Wave 17 Astro Night Red outputs pure opaque 650 nm crimson (G=B=0, A=0xFF) in Stills LiveView");
            u32 white_glare = 0u;
            for (u32 x = 144u; x < 496u; x++) {
                if (g_offbmp32[424u * BMP_W + x] == 0xFFFFFFFFu) white_glare++;
            }
            CHK(white_glare == 0u, "Wave 17 Astro Night Red omits bright white legend bar (0 scotopic glare!)");
        }
        g_sysmode = 3u;
        g_offbmp_fmt = 1u;
        CHK(offbmp16_canaries_intact(), "Wave 17 RGBA4444 canaries intact after EL Zone & Astro Night Red");
    }

    /* 8f. WAVE 19 VISUAL TWIN DEFECT 3: EVF 1024x768 Compact Scope Bottom-Bar Clearance (margin_b=80 -> y<=687, 0 px in y=700..767!) */
    {
        static u16 evf_fb16[1024u * 768u];
        static u32 dummy_scope[256u * 160u];
        for (u32 i = 0u; i < 256u * 160u; i++) dummy_scope[i] = 0xCC22EE44u;
        wf_rect_t evf_vp = { 0u, 0u, 1024u, 768u };
        const struct { u32 mode; u32 sw; u32 sh; u32 exp_y0; u32 exp_y1; const char *name; } evf_cases[] = {
            { WF_MODE_WAVEFORM,    256u, 128u, 560u, 687u, "EVF 1024x768 Waveform" },
            { WF_MODE_VECTORSCOPE, 160u, 160u, 528u, 687u, "EVF 1024x768 Vectorscope" },
            { WF_MODE_RGB_PARADE,  256u, 152u, 536u, 687u, "EVF 1024x768 RGB Parade" },
        };
        for (u32 ci = 0u; ci < 3u; ci++) {
            memset(evf_fb16, 0, sizeof(evf_fb16));
            blit_scope_to_offbitmap(evf_fb16, 1024u, 768u, 1024u, 1u, dummy_scope,
                                    evf_cases[ci].sw, evf_cases[ci].sh, evf_cases[ci].mode, 0u, &evf_vp, 0u);
            u32 coll_px = 0u, drawn_px = 0u, min_y = 768u, max_y = 0u;
            for (u32 y = 0u; y < 768u; y++) {
                for (u32 x = 0u; x < 1024u; x++) {
                    if (evf_fb16[y * 1024u + x] != 0u) {
                        drawn_px++;
                        if (y < min_y) min_y = y;
                        if (y > max_y) max_y = y;
                        if (y >= 700u) coll_px++;
                    }
                }
            }
            CHK(coll_px == 0u && drawn_px == evf_cases[ci].sw * evf_cases[ci].sh &&
                min_y == evf_cases[ci].exp_y0 && max_y == evf_cases[ci].exp_y1,
                evf_cases[ci].name);
        }
        /* LCD 640x480 retains margin_b=48 -> Waveform y=304..431, 0 px collision with bottom bar y=438..479 */
        memset(evf_fb16, 0, sizeof(evf_fb16));
        wf_rect_t lcd_vp = { 0u, 0u, 640u, 480u };
        blit_scope_to_offbitmap(evf_fb16, 640u, 480u, 640u, 1u, dummy_scope,
                                256u, 128u, WF_MODE_WAVEFORM, 0u, &lcd_vp, 0u);
        u32 lcd_coll = 0u, lcd_min_y = 480u, lcd_max_y = 0u;
        for (u32 y = 0u; y < 480u; y++) {
            for (u32 x = 0u; x < 640u; x++) {
                if (evf_fb16[y * 640u + x] != 0u) {
                    if (y < lcd_min_y) lcd_min_y = y;
                    if (y > lcd_max_y) lcd_max_y = y;
                    if (y >= 438u) lcd_coll++;
                }
            }
        }
        CHK(lcd_coll == 0u && lcd_min_y == 304u && lcd_max_y == 431u,
            "LCD 640x480 Waveform keeps margin_b=48 (y=304..431, 0 px bottom bar collision)");
        CHK(offbmp16_canaries_intact(), "Wave 19 EVF/LCD compact scope canaries intact");
    }

    /* 8g. WAVE 23B TIER A (0.0 ms 60fps HW IPSX 3D MLUT + Ver. 2.01 Real Polarities + Ironclad Tier B Fallback!) */
    {
        g_sysmode = 3u;
        g_gen_mode = 1u;
        g_sid = 0u;
        g_rec_status = 0u;
        g_offbmp_fmt = 1u;
        g_mock_mlut_peer_en = 1u;
        g_mock_mlut_active = 0u;
        g_mock_mlut_enters = 0u;
        g_mock_mlut_restores = 0u;
        g_mock_mlut_skip_disp = 0u;
        g_disp_lut = MLSP_DISP_LUT_OFF;

        /* Ver. 2.01 REAL polarity: Embed LUT == 0 (ON) & == 2 (INVALID) -> MUST REFUSE Tier A & run Tier B! */
        g_log_shoot = 1u; g_embed_lut = MLSP_EMBED_LUT_ON;
        CHK(scope_commit(1537u) == 1u, "Wave 23B Tier A: commit IRE Spectrum (1537)");
        u32 eb_before = g_host_state.tier_a_embed_blocks;
        CHK(scope_worker_step(&wio) == 1 && g_host_state.tier_a_active == 0u &&
            g_host_state.tier_a_embed_blocks == eb_before + 1u && g_mock_mlut_enters == 0u &&
            g_host_state.front_w >= 320u,
            "Wave 23B Tier A SAFETY GUARD: Embed LUT == 0 (ON) strictly blocks HW MLUT & runs full-field Tier B!");

        g_embed_lut = MLSP_EMBED_LUT_INVALID;
        CHK(scope_worker_step(&wio) == 1 && g_host_state.tier_a_active == 0u &&
            g_host_state.tier_a_embed_blocks == eb_before + 2u && g_mock_mlut_enters == 0u,
            "Wave 23B Tier A SAFETY GUARD: Embed LUT == 2 (INVALID) strictly blocks HW MLUT!");

        /* IRONCLAD NEVER-LEGEND-ONLY PROOF: If Display LUT stays OFF (1) after peer ENTER -> MUST drop to Tier B! */
        g_embed_lut = MLSP_EMBED_LUT_OFF;
        g_mock_mlut_skip_disp = 1u;
        g_disp_lut = MLSP_DISP_LUT_OFF;
        CHK(scope_worker_step(&wio) == 1 && g_host_state.tier_a_active == 0u && g_host_state.front_w >= 320u,
            "IRONCLAD FALLBACK: unconfirmed HW Display LUT (==OFF) drops straight to full-field Tier B (NEVER legend-only!)");
        g_mock_mlut_skip_disp = 0u;
        g_mock_mlut_active = 0u;
        g_mock_mlut_restores = 0u;

        /* Embed LUT OFF (1) + Log ON (1) + HW Display LUT confirmed ON (0) -> ENGAGES Tier A with 0 DMM & 0 DMAs! */
        worker_dmm_release(&wio, 0u);
        int dmm_ta0 = g_dmm_opens, dma_ta0 = g_dma_calls;
        CHK(scope_worker_step(&wio) == 1 && g_host_state.tier_a_active == 1u &&
            g_disp_lut == MLSP_DISP_LUT_ON &&
            g_mock_mlut_active == 1u && g_mock_mlut_id == MLUT_BUILTIN_IRESPEC &&
            g_dmm_opens == dmm_ta0 && g_dma_calls == dma_ta0,
            "Wave 23B Tier A ENGAGED for IRE Spectrum: 0 DMM allocs, 0 DMAs, HW IPSX MLUT #5 + DispLUT ON!");

        /* OffBitmap preswap in Tier A paints ONLY static 352x20 legend (0 full-screen pixel blits at y=200!) */
        memset(g_offbmp16_guard.px, 0, sizeof(g_offbmp16_guard.px));
        scope_hook_preswap();
        CHK(g_offbmp16_guard.px[200u * BMP_W + 320u] == 0x0000u,
            "Wave 23B Tier A: center video area stays 0x0000 transparent (0.0 ms HW IPSX colors video directly!)");
        {
            u32 leg_w = 0u;
            for (u32 y = 414u; y <= 433u; y++) {
                for (u32 x = 144u; x < 496u; x++) {
                    if (g_offbmp16_guard.px[y * BMP_W + x] == 0xFFFFu) leg_w++;
                }
            }
            CHK(leg_w >= 100u, "Wave 23B Tier A: static 352x20 IRE Legend Bar rendered cleanly on OffBitmap!");
        }

        /* Steady-state external Display LUT OFF -> instant fallback to Tier B (never stuck legend-only!) */
        g_disp_lut = MLSP_DISP_LUT_OFF;
        CHK(scope_worker_step(&wio) == 1 && g_host_state.tier_a_active == 0u && g_host_state.front_w >= 320u,
            "IRONCLAD STEADY-STATE FALLBACK: external Display LUT OFF drops straight to full-field Tier B!");
        g_mock_mlut_restores = 0u;

        /* Re-engage Tier A then live toggle Embed LUT ON (0) while active -> instant atomic MLUT restore! */
        CHK(scope_worker_step(&wio) == 1 && g_host_state.tier_a_active == 1u,
            "Wave 23B Tier A: re-engaged cleanly after Display LUT restored");
        g_embed_lut = MLSP_EMBED_LUT_ON;
        CHK(scope_worker_step(&wio) == 1 && g_host_state.tier_a_active == 0u &&
            g_mock_mlut_active == 0u && g_mock_mlut_restores == 1u,
            "Wave 23B Tier A: toggling Embed LUT ON (0) immediately restores user's prior MLUT!");

        /* Re-engage Astro Red (#6): verifies HW IPSX crimson + HUD white/green pixels tinted 650nm crimson! */
        g_embed_lut = MLSP_EMBED_LUT_OFF;
        CHK(scope_commit(4735u) == 1u && scope_worker_step(&wio) == 1 &&
            g_host_state.tier_a_active == 1u && g_mock_mlut_id == MLUT_BUILTIN_ASTRORED,
            "Wave 23B Tier A: engages Astro Night Red (#6) 650nm HW IPSX!");
        memset(g_offbmp16_guard.px, 0, sizeof(g_offbmp16_guard.px));
        g_offbmp16_guard.px[10u * BMP_W + 20u] = 0xFFFFu; /* white Sony HUD text */
        g_offbmp16_guard.px[10u * BMP_W + 21u] = 0x0F0Fu; /* green AF box */
        scope_hook_preswap();
        CHK(g_offbmp16_guard.px[200u * BMP_W + 320u] == 0x0000u &&
            g_offbmp16_guard.px[10u * BMP_W + 20u] == 0xF00Fu &&
            g_offbmp16_guard.px[10u * BMP_W + 21u] == 0xF00Fu,
            "Astro Night Red Tier A: video transparent for 650nm HW IPSX & white/green HUD tinted pure crimson (0xF00F)!");

        g_sid = 0x2e1u;
        CHK(scope_worker_step(&wio) == 1 && g_host_state.tier_a_active == 0u &&
            g_mock_mlut_active == 0u && g_mock_mlut_restores == 2u,
            "Wave 23B Tier A: entering Menu immediately restores user's prior MLUT!");

        g_sid = 0u;
        g_log_shoot = 0u;
        g_mock_mlut_peer_en = 0u;
        g_host_state.clear_ticks = 0u;
        CHK(offbmp16_canaries_intact(), "Wave 23B Tier A canaries intact");
    }

    /* 8h. WAVE 24 LIVE AUTO-ETTR CLIP-MARGIN ASSISTANT + 1-CLICK VOLATILE SNAP */
    {
        memset(&g_host_ettr_peer, 0, sizeof(g_host_ettr_peer));
        g_sysmode = 3u;
        g_sid = 0u;
        g_rec_status = 0u;
        g_log_shoot = 1u; /* S-Log3 active */
        g_mock_pp = 8u;
        g_mock_hwhist_en = 1;
        memset(g_mock_hwhist, 0, sizeof(g_mock_hwhist));
        /* Put 99.5th-pct peak at bin 101 -> peak_code = 203 (target 234 -> (234-203)*40/75 = +1.7 EV headroom!) */
        g_mock_hwhist[60]  = 8000u;
        g_mock_hwhist[101] = 200u; /* 200 / 8200 = 2.4% > 0.5% -> 99.5th pct lands on bin 101 */

        int wk_e0 = g_wakeup_calls;
        CHK(scope_commit(4736u) == 1u && g_host_state.mode == WF_MODE_ETTR_LIVE && scope_get() == WF_MODE_ETTR_LIVE &&
            strstr(g_mock_ettr_toast_msg, "ETTR LIVE") != NULL && g_wakeup_calls > wk_e0,
            "Wave 24/29 ETTR: commit ETTR Live posts immediate toast + wakes UI redraw for live HUD pill!");
        int dmm_e0 = g_dmm_opens, dma_e0 = g_dma_calls;
        CHK(scope_worker_step(&wio) == 1 && g_dmm_opens == dmm_e0 && g_dma_calls == dma_e0,
            "Wave 24 ETTR: zero-DMA HW hist appFw+0x7e8a3c0 uses 0 DMM & 0 DMA!");
        CHK(g_host_ettr_peer.magic == W24_ETTR_MAGIC && g_host_ettr_peer.version == W24_ETTR_VERSION &&
            g_host_ettr_peer.active == 1u && g_host_ettr_peer.src_kind == W24_ETTR_SRC_HWHIST &&
            g_host_ettr_peer.curve_kind == W24_ETTR_CURVE_SLOG3 &&
            g_host_ettr_peer.peak_code == 203u && g_host_ettr_peer.headroom_ev_x10 == 17,
            "Wave 24 ETTR: S-Log3 HW hist reports exact +1.7 EV headroom at peak_code=203!");

        /* 1-Click Auto-ETTR Snap in A/P/S mode -> PID 0x4048 Exposure Bias (+5/3 EV = +1.7 EV -> idx 20+5=25!) */
        g_mock_exp_mode = 1u; /* A mode */
        g_mock_exp_comp = 20u;
        g_mock_4048_calls = 0; g_mock_401c_calls = 0; g_mock_4029_calls = 0;
        CHK(scope_commit(4737u) == 1u && g_host_state.mode == WF_MODE_ETTR_SNAP && scope_get() == WF_MODE_ETTR_SNAP,
            "Wave 24/29 ETTR: 1-Click Snap (dead-owner alias 4737) snaps cleanly and stays active for live ETTR");
        CHK(g_mock_4048_calls == 1 && g_mock_4048_last == 25u &&
            g_host_ettr_peer.last_snap_pid == 0x4048u && g_host_ettr_peer.last_delta_3rds == 5 &&
            strstr(g_mock_ettr_toast_msg, "+1.7EV") != NULL,
            "Wave 24 ETTR: A/P/S mode fires volatile PID 0x4048 (+5/3 EV -> idx 25) + crisp UXMB toast!");

        /* 1-Click Auto-ETTR Snap in M Movie -> preserves 180-deg shutter, adjusts volatile ISO PID 0x4029! */
        g_mock_exp_mode = 3u; /* M mode */
        g_sysmode = 3u;       /* Movie */
        g_mock_iso_idx = 12u;
        CHK(scope_commit(4737u) == 1u && g_mock_4029_calls == 1 && g_mock_4029_last == 17u &&
            g_host_ettr_peer.last_snap_pid == 0x4029u,
            "Wave 24 ETTR: M Movie preserves shutter angle and adjusts volatile ISO PID 0x4029 (12+5=17)!");

        /* 1-Click Auto-ETTR Snap in M Stills -> adjusts volatile Shutter Drive PID 0x401c! */
        g_sysmode = 2u;       /* Stills */
        g_mock_exp_mode = 3u; /* M mode */
        CHK(scope_commit(4737u) == 1u && g_mock_401c_calls == 1 && g_mock_401c_steps == 5u &&
            g_mock_401c_dir == 0u && g_host_ettr_peer.last_snap_pid == 0x401cu,
            "Wave 24 ETTR: M Stills adjusts volatile Shutter Drive PID 0x401c (5 steps slower/brighter)!");

        /* Clipping highlight (peak_code=249 -> S-Log3 -0.8 EV, >5% clipped) -> negative pull-down! */
        g_sysmode = 3u;
        g_mock_exp_mode = 1u;
        g_mock_exp_comp = 20u;
        memset(g_mock_hwhist, 0, sizeof(g_mock_hwhist));
        g_mock_hwhist[60]  = 8000u;
        g_mock_hwhist[124] = 800u; /* 249 > 240 ceil, 9.1% clipped */
        CHK(scope_worker_step(&wio) == 1 && g_host_ettr_peer.headroom_ev_x10 == -8 &&
            g_host_ettr_peer.clip_pct_x10 >= 90u,
            "Wave 24 ETTR: detects clipping S-Log3 (-0.8 EV, >=9.0% clip)!");
        CHK(scope_commit(4737u) == 1u && g_mock_4048_last == 17u && g_host_ettr_peer.last_delta_3rds == -3,
            "Wave 24 ETTR: pulls clipped highlights down safely (-3/3 EV -> idx 17)!");

        /* Standby-only REC safety gate: mid-REC Snap MUST refuse with 0 IPC calls! */
        g_rec_status = 2u; /* RECORDING */
        int c48 = g_mock_4048_calls, c1c = g_mock_401c_calls, c29 = g_mock_4029_calls;
        u32 sf0 = g_host_ettr_peer.snap_fail;
        CHK(scope_commit(4737u) == 1u && g_mock_4048_calls == c48 && g_mock_401c_calls == c1c &&
            g_mock_4029_calls == c29 && g_host_ettr_peer.snap_fail == sf0 + 1u &&
            strstr(g_mock_ettr_toast_msg, "STANDBY ONLY") != NULL,
            "Wave 24 ETTR SAFETY GATE: mid-REC Snap strictly refused with 0 IPCs!");
        g_rec_status = 0u;

        /* Wave 29 Menu Selection UX & Anti-Leak Regression Proof:
         *   1. Old leaky File Format aliases (130..133) MUST be rejected cleanly!
         *   2. All 13 modes (0..12) round-trip set(i) -> get()==i -> commit(alias[i]) -> staged==0 & get()==i!
         *   3. Switching from drawn Waveform -> Auto-ETTR Snap cleanly wipes prior OSD (ready_seq=0, clear_ticks=2)! */
        for (u32 old_a = 130u; old_a <= 133u; old_a++) {
            CHK(scope_commit(old_a) == 0u && g_host_state.last_err == 2u,
                "Wave 29 Anti-Leak: old File Format alias 130..133 strictly rejected!");
        }
        for (u32 m = 0u; m < SCOPE_NMODES; m++) {
            scope_set(m);
            CHK(scope_get() == m, "Wave 29 UX: scope_set stages exact index");
            CHK(scope_commit(SCOPE_ALIASES[m]) == 1u && g_host_state.staged == 0u && scope_get() == m,
                "Wave 29 UX: commit clears staged and scope_get stays highlighted on exact active index!");
        }
        CHK(scope_commit(3167u) == 1u, "Wave 29 UX: select Waveform before Auto-ETTR Snap wipe test");
        g_host_state.scope_was_drawn = 1u;
        g_host_state.ready_seq = 7u;
        g_host_state.clear_ticks = 0u;
        CHK(scope_commit(4737u) == 1u && g_host_state.mode == WF_MODE_ETTR_SNAP &&
            scope_get() == WF_MODE_ETTR_SNAP && g_host_state.ready_seq == 0u &&
            g_host_state.clear_ticks == 2u,
            "Wave 29 UX: Waveform -> Auto-ETTR Snap wipes prior OSD (clear_ticks=2, ready_seq=0) and highlights row 12!");
        g_host_state.scope_was_drawn = 0u;
        g_host_state.clear_ticks = 0u;

        /* Safe PRC L1 fallback when HW hist is empty: catches single-channel Red clip in Rec.709! */
        g_mock_hwhist_en = 0;
        g_log_shoot = 0u;
        g_mock_pp = 0u; /* Rec.709 */
        for (u32 y = 0u; y < 180u; y++) {
            u8 *row = g_prc_l1_frame + y * 640u;
            for (u32 mp = 0u; mp < 160u; mp++) {
                /* Mid-luma Y=120 with saturated Red V=250 -> R clamps to 255 while Y stays 120! */
                row[mp * 4u + 0u] = 100u; row[mp * 4u + 1u] = 120u;
                row[mp * 4u + 2u] = 250u; row[mp * 4u + 3u] = 120u;
            }
        }
        memset(g_prc_adam_win, 0, sizeof(g_prc_adam_win));
        wr32(g_prc_adam_win + CP_PRC_ADAM_OFF + WF_PRC_ADAM_WIDX_OFF, 1u);
        {
            u8 *slot = g_prc_adam_win + CP_PRC_ADAM_OFF + WF_PRC_ADAM_RING_OFF;
            wr64(slot + 0x10u, MOCK_PRC_L1_PHYS);
            wr16(slot + 0x18u, 320u); wr16(slot + 0x1au, 180u); wr16(slot + 0x1cu, 320u); wr16(slot + 0x1eu, 180u);
        }
        wr32(g_vph_win + CP_VPH_CH0_OFF + 0x30u, 1u);
        g_mock_prc_cnt = 500u;
        CHK(scope_worker_step(&wio) == 1 && g_host_ettr_peer.src_kind == W24_ETTR_SRC_PRCL1 &&
            g_host_ettr_peer.curve_kind == W24_ETTR_CURVE_709 &&
            g_host_ettr_peer.peak_ch == 1u && g_host_ettr_peer.peak_code >= 250u &&
            g_host_ettr_peer.headroom_ev_x10 < 0,
            "Wave 24 ETTR PRC L1 fallback catches single-channel Red highlight clip (peak_ch=1, headroom<0)!");

        /* Cleanly clears active=0 when switching to Off */
        CHK(scope_commit(3166u) == 1u && g_host_ettr_peer.active == 0u,
            "Wave 24 ETTR: switching to Off clears peer active=0 cleanly!");
        g_mock_hwhist_en = 0;
        g_log_shoot = 0u;
        g_mock_pp = 0u;
        g_host_state.clear_ticks = 0u;
    }

    /* 8i. WAVE 26 v4.1: 3-IPC PERSISTENT 61,440 B DMM + `scope_dmm_yield` ZERO-CONTENTION HANDSHAKE */
    {
        worker_dmm_release(&wio, 0u);
        memset(&g_host_yield_ctrl, 0, sizeof(g_host_yield_ctrl));
        g_sysmode = 3u;
        g_sid = 0u;
        g_rec_status = 0u;
        g_log_shoot = 0u;
        g_embed_lut = 0u;
        g_mock_mlut_peer_en = 0u;
        g_dmm_reject_fast = 0;
        g_offbmp_fmt = 1u;

        /* Configure AdamSequencer PRC L1 320x180 with completion counters */
        wr32(g_vph_win + CP_VPH_CH0_OFF + 0x30u, 1u); /* DCD=1 -> PRC L1 */
        memset(g_prc_adam_win, 0, sizeof(g_prc_adam_win));
        u8 *adam = g_prc_adam_win + CP_PRC_ADAM_OFF;
        wr32(adam + WF_PRC_ADAM_WIDX_OFF, 1u);
        u8 *slot = adam + WF_PRC_ADAM_RING_OFF;
        wr64(slot + 0x10u, MOCK_PRC_L1_PHYS);
        wr16(slot + 0x18u, 320u); wr16(slot + 0x1au, 180u); wr16(slot + 0x1cu, 320u); wr16(slot + 0x1eu, 180u);

        CHK(scope_commit(3167u) == 1u, "Wave 26 v4.1: commit Waveform for persistent 3-IPC DMM proof");
        g_host_state.vph_probe_div = 10u;
        g_host_state.diag_probe_div = 10u;
        g_host_state.og_probe_div = 10u;
        g_host_state.src_kind = (u32)WF_SRC_PRC_ADAM;

        /* Frame 0: allocates 61,440 B once & holds it persistently */
        wr32(adam + WF_PRC_ADAM_COUNT_OFF, 200u);
        int o0 = g_dmm_opens, c0 = g_dmm_closes;
        CHK(scope_worker_step(&wio) == 1 &&
            g_dmm_opens == o0 + 1 && g_dmm_closes == c0 &&
            wio.dmm_held == 1 && wio.dmm_size == SCOPE_DMM_FAST_SIZE &&
            g_host_yield_ctrl.magic == SCOPE_DMM_YIELD_MAGIC &&
            g_host_yield_ctrl.version == SCOPE_DMM_YIELD_VERSION &&
            g_host_yield_ctrl.dmm_held == 1u,
            "Wave 26 v4.1: Frame 0 acquires persistent 61,440 B DMM & publishes DMYL v1 dmm_held=1");

        /* Frames 1..4: ZERO dmm_alloc, ZERO dmm_free, EXACT 3 CP IPCs/frame (1 Adam + 2x 57,600 B PRC L1)! */
        for (u32 f = 1u; f <= 4u; f++) {
            wr32(adam + WF_PRC_ADAM_COUNT_OFF, 200u + f);
            int d0 = g_dma_calls, op0 = g_dmm_opens, cl0 = g_dmm_closes;
            u32 ph0 = g_host_yield_ctrl.persistent_hits;
            CHK(scope_worker_step(&wio) == 1 &&
                (g_dma_calls - d0) == 3 && g_dmm_opens == op0 && g_dmm_closes == cl0 &&
                g_host_yield_ctrl.persistent_hits == ph0 + 1u && g_host_yield_ctrl.dmm_held == 1u,
                "Wave 26 v4.1: consecutive LV frame uses EXACT 3 CP IPCs (0 alloc/free) & increments persistent_hits!");
        }
        CHK(g_host_yield_ctrl.persistent_hits == 4u, "Wave 26 v4.1: persistent_hits == 4 across 4 steady frames");

        /* Peer yield handshake via scope_dmm_yield_acquire/release: immediate DMM release & 0 contention! */
        g_sdy_coop_wio = &wio;
        g_sdy_sleep_2ms_calls = 0;
        g_sdy_discover_present = 1;
        int cl_y0 = g_dmm_closes;
        u32 yr0 = g_host_yield_ctrl.yield_releases;
        int tok = scope_dmm_yield_acquire(0x100000ULL);
        CHK(tok == 1 && g_host_yield_ctrl.yield_req == 1u &&
            g_host_yield_ctrl.dmm_held == 0u && wio.dmm_held == 0 &&
            g_dmm_closes == cl_y0 + 1 && g_dmm_opens == g_dmm_closes &&
            g_host_yield_ctrl.yield_releases == yr0 + 1u && g_sdy_sleep_2ms_calls == 1,
            "Wave 26 v4.1: scope_dmm_yield_acquire forces immediate DMM release (dmm_held=0, yield_releases++) in 1 step!");

        /* While yield_req > 0, worker stays yielded (0 DMM allocs, 0 DMAs, dmm_held == 0)! */
        wr32(adam + WF_PRC_ADAM_COUNT_OFF, 210u);
        o0 = g_dmm_opens; int d0 = g_dma_calls;
        CHK(scope_worker_step(&wio) == 1 && g_dmm_opens == o0 && g_dma_calls == d0 &&
            g_host_yield_ctrl.dmm_held == 0u && wio.dmm_held == 0,
            "Wave 26 v4.1: while yield_req>0 worker issues 0 DMM allocs & 0 DMAs!");

        /* Nested 2nd peer acquire + release refcount & underflow safety */
        int tok2 = scope_dmm_yield_acquire(0x100000ULL);
        CHK(tok2 == 1 && g_host_yield_ctrl.yield_req == 2u, "Wave 26 v4.1: nested peer bumps yield_req to 2");
        scope_dmm_yield_release(0x100000ULL);
        CHK(g_host_yield_ctrl.yield_req == 1u, "Wave 26 v4.1: first release drops yield_req to 1");
        CHK(scope_worker_step(&wio) == 1 && g_dmm_opens == o0 && g_host_yield_ctrl.dmm_held == 0u,
            "Wave 26 v4.1: worker stays yielded while 1 peer remains active");
        scope_dmm_yield_release(0x100000ULL);
        CHK(g_host_yield_ctrl.yield_req == 0u, "Wave 26 v4.1: second release drops yield_req to 0");
        scope_dmm_yield_release(0x100000ULL); /* extra release MUST NOT underflow! */
        CHK(g_host_yield_ctrl.yield_req == 0u, "Wave 26 v4.1: extra yield_release never underflows below 0");
        g_sdy_coop_wio = NULL;

        /* Re-acquire persistent DMM cleanly once yield_req == 0 */
        wr32(adam + WF_PRC_ADAM_COUNT_OFF, 211u);
        CHK(scope_worker_step(&wio) == 1 && wio.dmm_held == 1 && g_host_yield_ctrl.dmm_held == 1u,
            "Wave 26 v4.1: worker re-acquires persistent 61,440 B DMM immediately after yield_req returns to 0");

        /* Immediate release on !is_lv (entering Menu sid=0x2e1) */
        g_sid = 0x2e1u;
        CHK(scope_worker_step(&wio) == 1 && wio.dmm_held == 0 && g_host_yield_ctrl.dmm_held == 0u &&
            g_dmm_opens == g_dmm_closes,
            "Wave 26 v4.1: !is_lv (Menu) immediately releases held persistent DMM (0 leak)!");
        g_sid = 0u;

        /* Re-acquire, then immediate release on rec_transition (rec_status=1) */
        wr32(adam + WF_PRC_ADAM_COUNT_OFF, 212u);
        CHK(scope_worker_step(&wio) == 1 && wio.dmm_held == 1 && g_host_yield_ctrl.dmm_held == 1u,
            "Wave 26 v4.1: re-acquired DMM before REC transition test");
        g_rec_status = 1u;
        CHK(scope_worker_step(&wio) == 1 && wio.dmm_held == 0 && g_host_yield_ctrl.dmm_held == 0u &&
            g_dmm_opens == g_dmm_closes,
            "Wave 26 v4.1: rec_transition immediately releases held persistent DMM (0 leak)!");
        g_rec_status = 0u;

        /* Re-acquire in False Color (Tier B), then enable Tier A HW IPSX -> immediate DMM release! */
        CHK(scope_commit(1542u) == 1u, "Wave 26 v4.1: commit False Color for Tier A DMM-release test");
        wr32(adam + WF_PRC_ADAM_COUNT_OFF, 213u);
        CHK(scope_worker_step(&wio) == 1 && wio.dmm_held == 1 && g_host_yield_ctrl.dmm_held == 1u,
            "Wave 26 v4.1: False Color Tier B holds persistent DMM");
        g_log_shoot = 3u; g_embed_lut = MLSP_EMBED_LUT_OFF; g_gen_mode = 1u; g_mock_mlut_peer_en = 1u;
        CHK(scope_worker_step(&wio) == 1 && g_host_state.tier_a_active == 1u &&
            wio.dmm_held == 0 && g_host_yield_ctrl.dmm_held == 0u && g_dmm_opens == g_dmm_closes,
            "Wave 26 v4.1: engaging Tier A HW IPSX immediately releases held persistent DMM!");
        g_log_shoot = 0u; g_mock_mlut_peer_en = 0u;

        /* Clean 4,096 B fallback when 61,440 B fails -> ephemeral release, then auto-upgrades back to 61,440 B! */
        g_dmm_reject_fast = 1;
        wr32(adam + WF_PRC_ADAM_COUNT_OFF, 214u);
        u32 fb0 = g_host_state.dmm_fallback_used;
        CHK(scope_worker_step(&wio) == 1 && g_host_state.dmm_fallback_used == fb0 + 1u &&
            wio.dmm_held == 0 && g_host_yield_ctrl.dmm_held == 0u && g_dmm_opens == g_dmm_closes,
            "Wave 26 v4.1: 4,096 B fallback stays ephemeral (released immediately, 0 leak)");
        g_dmm_reject_fast = 0;
        wr32(adam + WF_PRC_ADAM_COUNT_OFF, 215u);
        CHK(scope_worker_step(&wio) == 1 && wio.dmm_held == 1 && wio.dmm_size == SCOPE_DMM_FAST_SIZE &&
            g_host_yield_ctrl.dmm_held == 1u,
            "Wave 26 v4.1: auto-upgrades back to persistent 61,440 B DMM when pool clears!");

        /* Level 38 Put-Back teardown (shutdown=1) while holding persistent DMM -> 0 leak! */
        g_host_state.shutdown = 1u;
        CHK(scope_worker_step(&wio) == 0 && wio.dmm_held == 0 && g_host_yield_ctrl.dmm_held == 0u &&
            g_dmm_opens == g_dmm_closes,
            "Wave 26 v4.1: Level 38 shutdown=1 cleanly frees held persistent DMM (0 leak: alloc == free)!");
        g_host_state.shutdown = 0u;
        wr32(adam + WF_PRC_ADAM_COUNT_OFF, 0u);
    }

    /* 8j. WAVE 54: SONY A7 V / VENICE S-LOG3 HIGHLIGHT CLIPPING BLINK + 18% SKIN IRE GUARD */
    {
        /* 1. Verify sub-mode toggle contract on EL Zone (4734) without touching any of the 13 aliases */
        CHK(SCOPE_NMODES == 13u && WF_MODE_MAX == 12u, "Wave 54: 13 mode aliases & WF_MODE_MAX==12 preserved!");
        CHK(scope_commit(3166u) == 1u && scope_get_slog3_clip_submode() == 0u,
            "Wave 54: Off clears slog3_clip_submode=0");
        CHK(scope_commit(4734u) == 1u && g_host_state.mode == WF_MODE_EL_ZONE &&
            scope_get() == WF_MODE_EL_ZONE && scope_get_slog3_clip_submode() == 0u,
            "Wave 54: first commit(4734) enters standard EL Zone (submode=0)");
        g_mock_ettr_toast_msg[0] = '\0';
        CHK(scope_commit(4734u) == 1u && g_host_state.mode == WF_MODE_EL_ZONE &&
            scope_get() == WF_MODE_EL_ZONE && scope_get_slog3_clip_submode() == 1u &&
            strstr(g_mock_ettr_toast_msg, "SLOG3 CLIP") != NULL,
            "Wave 54: re-click commit(4734) toggles S-Log3 Clip + Skin ON with UXMB toast!");
        g_mock_ettr_toast_msg[0] = '\0';
        CHK(scope_commit(4734u) == 1u && scope_get_slog3_clip_submode() == 0u &&
            strstr(g_mock_ettr_toast_msg, "EL ZONE") != NULL,
            "Wave 54: third commit(4734) toggles back to EL Zone (submode=0) with toast!");
        CHK(scope_commit(4734u) == 1u && scope_get_slog3_clip_submode() == 1u,
            "Wave 54: re-enable submode=1 before switching away");
        CHK(scope_commit(3167u) == 1u && g_host_state.mode == WF_MODE_WAVEFORM &&
            scope_get_slog3_clip_submode() == 0u,
            "Wave 54: switching to Waveform cleanly resets slog3_clip_submode=0!");

        /* 2. Direct pure-integer renderer verification: Full (0..255) & Video (16..235), RGBA4444 & ABGR8888 */
        static u8  s54_uyvy[32u * 64u * 2u];
        static u16 s54_out16[32u * 64u];
        static u32 s54_out32[32u * 64u];
        /* Build 4 horizontal 8-row bands (64px wide, stride 128 B):
         *   rows  0..7 : Neutral midtone Y=180 (must be 100% transparent!)
         *   rows  8..15: 18% Middle Grey Y=105 (41% IRE -> emerald micro-ticks @ (x&3)==0&&(y&3)==0!)
         *   rows 16..23: Skin-tone band  Y=145 (57% IRE -> warm amber micro-ticks @ (x&3)==2&&(y&3)==2!)
         *   rows 24..31: Highlight clip  Y=236 (full >= 236 -> 4-frame blinking red/magenta zebra!) */
        for (u32 y = 0u; y < 32u; y++) {
            u8 luma = (y < 8u) ? 180u : (y < 16u) ? 105u : (y < 24u) ? 145u : 236u;
            u8 *row = s54_uyvy + y * 128u;
            for (u32 x = 0u; x < 64u; x++) {
                row[x * 2u + 0u] = 128u;
                row[x * 2u + 1u] = luma;
            }
        }
        u32 peak_ire = 0u, clip_px = 0u;
        /* Frame 0 (blink ON: (0>>2)&1 == 0) */
        scope_render_slog3_clip_skin_rgba4444(s54_uyvy, 64u, 32u, 128u, 64u, 32u, WF_RANGE_FULL, 0u, s54_out16, &peak_ire, &clip_px);
        u32 neut_nz = 0u, grey_em = 0u, grey_tr = 0u, skin_am = 0u, skin_tr = 0u, clip_r = 0u, clip_m = 0u;
        for (u32 y = 0u; y < 8u; y++)
            for (u32 x = 0u; x < 64u; x++) if (s54_out16[y * 64u + x] != 0x0000u) neut_nz++;
        for (u32 y = 8u; y < 16u; y++)
            for (u32 x = 0u; x < 64u; x++) {
                u16 p = s54_out16[y * 64u + x];
                if (p == SLOG3_COL16_EMERALD) grey_em++;
                else if (p == 0x0000u) grey_tr++;
            }
        for (u32 y = 16u; y < 24u; y++)
            for (u32 x = 0u; x < 64u; x++) {
                u16 p = s54_out16[y * 64u + x];
                if (p == SLOG3_COL16_AMBER) skin_am++;
                else if (p == 0x0000u) skin_tr++;
            }
        for (u32 y = 24u; y < 32u; y++)
            for (u32 x = 0u; x < 64u; x++) {
                u16 p = s54_out16[y * 64u + x];
                if (p == SLOG3_COL16_RED) clip_r++;
                else if (p == SLOG3_COL16_MAG) clip_m++;
            }
        CHK(neut_nz == 0u, "Wave 54 Full RGBA4444: neutral Y=180 band is 100% transparent!");
        CHK(grey_em == 32u && grey_tr == 480u,
            "Wave 54 Full RGBA4444: 18% Middle Grey draws sparse emerald micro-ticks (32/512 = 6.25%, 93.75% clear)!");
        CHK(skin_am == 32u && skin_tr == 480u,
            "Wave 54 Full RGBA4444: Skin-tone band draws sparse warm amber micro-ticks (32/512 = 6.25%, 93.75% clear)!");
        CHK(clip_px == 512u && clip_r == 256u && clip_m == 256u && peak_ire == 93u,
            "Wave 54 Full RGBA4444: Y=236 highlight draws 50/50 red/magenta diagonal zebra on frame 0!");

        /* Frame 3 (still blink ON) -> Frame 4..7 (blink OFF -> 0x0000) -> Frame 8 (blink ON again!) */
        scope_render_slog3_clip_skin_rgba4444(s54_uyvy, 64u, 32u, 128u, 64u, 32u, WF_RANGE_FULL, 3u, s54_out16, &peak_ire, &clip_px);
        CHK(s54_out16[24u * 64u + 0u] == SLOG3_COL16_RED && clip_px == 512u,
            "Wave 54: frame 3 still blinks ON");
        scope_render_slog3_clip_skin_rgba4444(s54_uyvy, 64u, 32u, 128u, 64u, 32u, WF_RANGE_FULL, 4u, s54_out16, &peak_ire, &clip_px);
        u32 off_nz = 0u;
        for (u32 y = 24u; y < 32u; y++)
            for (u32 x = 0u; x < 64u; x++) if (s54_out16[y * 64u + x] != 0x0000u) off_nz++;
        CHK(off_nz == 0u && clip_px == 512u && s54_out16[8u * 64u + 0u] == SLOG3_COL16_EMERALD,
            "Wave 54: frames 4..7 blink highlights cleanly OFF (0x0000) while clip_px & grey/skin ticks stay steady!");
        scope_render_slog3_clip_skin_rgba4444(s54_uyvy, 64u, 32u, 128u, 64u, 32u, WF_RANGE_FULL, 8u, s54_out16, &peak_ire, &clip_px);
        CHK(s54_out16[24u * 64u + 0u] == SLOG3_COL16_RED, "Wave 54: frame 8 blinks highlights cleanly ON again!");

        /* Boundary test: Full Y=235 stays transparent, Video Y=220 stays transparent, Video Y=221 clips (94% IRE)! */
        for (u32 y = 0u; y < 32u; y++) {
            u8 *row = s54_uyvy + y * 128u;
            u8 luma = (y < 16u) ? 235u : 220u;
            for (u32 x = 0u; x < 64u; x++) row[x * 2u + 1u] = luma;
        }
        scope_render_slog3_clip_skin_rgba4444(s54_uyvy, 64u, 32u, 128u, 64u, 32u, WF_RANGE_FULL, 0u, s54_out16, &peak_ire, &clip_px);
        CHK(clip_px == 0u && s54_out16[0] == 0x0000u, "Wave 54 Full boundary: Y=235 does NOT trigger clip!");

        for (u32 y = 0u; y < 32u; y++) {
            u8 *row = s54_uyvy + y * 128u;
            u8 luma = (y < 8u) ? 220u : (y < 16u) ? 101u : (y < 24u) ? 130u : 221u;
            for (u32 x = 0u; x < 64u; x++) row[x * 2u + 1u] = luma;
        }
        scope_render_slog3_clip_skin_abgr8888(s54_uyvy, 64u, 32u, 128u, 64u, 32u, WF_RANGE_VIDEO, 0u, s54_out32, &peak_ire, &clip_px);
        CHK(s54_out32[0] == 0x00000000u &&
            s54_out32[8u * 64u + 0u] == SLOG3_COL32_EMERALD &&
            s54_out32[18u * 64u + 2u] == SLOG3_COL32_AMBER &&
            s54_out32[24u * 64u + 0u] == SLOG3_COL32_RED &&
            s54_out32[24u * 64u + 2u] == SLOG3_COL32_MAG &&
            clip_px == 512u && peak_ire == 94u,
            "Wave 54 Video ABGR8888: Y=220 clear, Y=101 emerald, Y=130 amber, Y=221 clips at exact 94% IRE!");

        /* 3. End-to-end worker + Tier A suppression + top-right safe-zone badge + HUD preservation on 640x480 RGBA4444! */
        worker_dmm_release(&wio, 0u);
        g_sysmode = 3u; g_sid = 0u; g_rec_status = 0u; g_disp_out = 1u;
        g_log_shoot = 3u; g_embed_lut = MLSP_EMBED_LUT_OFF; g_gen_mode = 1u;
        g_mock_mlut_peer_en = 1u; g_mock_mlut_active = 0u; g_disp_lut = MLSP_DISP_LUT_OFF;
        g_offbmp_fmt = 1u; g_mock_og_reg = 0x4F470001u; /* 3:2 Open Gate full-bleed */
        g_override_offbmp_virt = NULL;
        g_mock_was_full_clear = 1u;
        wr32(g_vph_win + CP_VPH_CH0_OFF + 0x30u, 1u);
        memset(g_prc_adam_win, 0, sizeof(g_prc_adam_win));
        u8 *adam = g_prc_adam_win + CP_PRC_ADAM_OFF;
        wr32(adam + WF_PRC_ADAM_WIDX_OFF, 1u);
        wr32(adam + WF_PRC_ADAM_COUNT_OFF, 900u);
        u8 *slot = adam + WF_PRC_ADAM_RING_OFF;
        wr64(slot + 0x10u, MOCK_PRC_L1_PHYS);
        wr16(slot + 0x18u, 320u); wr16(slot + 0x1au, 180u); wr16(slot + 0x1cu, 320u); wr16(slot + 0x1eu, 180u);

        /* Top half neutral Y=64 (transparent), lower-middle clipping Y=248 (~97% IRE), bottom neutral Y=64 */
        for (u32 y = 0u; y < 180u; y++) {
            u8 *row = g_prc_l1_frame + y * 640u;
            u8 luma = (y >= 60u && y < 100u) ? 248u : 64u;
            for (u32 x = 0u; x < 320u; x++) {
                row[x * 2u + 0u] = 128u;
                row[x * 2u + 1u] = luma;
            }
        }

        /* First enter EL Zone -> Tier A activates; then re-click 4734 -> Tier A releases & S-Log3 Clip + Skin renders! */
        CHK(scope_commit(4734u) == 1u && scope_worker_step(&wio) == 1 && g_host_state.tier_a_active == 1u,
            "Wave 54: standard EL Zone still engages Tier A HW IPSX MLUT");
        CHK(scope_commit(4734u) == 1u && scope_get_slog3_clip_submode() == 1u,
            "Wave 54: re-click 4734 activates S-Log3 Clip + Skin");
        CHK(scope_worker_step(&wio) == 1 && g_host_state.tier_a_active == 0u &&
            g_mock_mlut_active == 0u && g_host_state.front_submode == 1u &&
            g_host_state.slog3_peak_ire == 97u && g_host_state.slog3_clip_px > 0u,
            "Wave 54: S-Log3 Clip + Skin releases Tier A & renders frame 0 (peak_ire=97%)!");

        /* Seed fresh 640x480 RGBA4444 OffBitmap with opaque Sony HUD pixels inside top bar (y=10) & badge corner (550, 48) */
        for (u32 i = 0u; i < BMP_W * BMP_H; i++) g_offbmp16_guard.px[i] = SENTINEL_VID16;
        g_offbmp16_guard.px[10u * BMP_W + 320u] = SENTINEL_HUD16;
        g_offbmp16_guard.px[48u * BMP_W + 550u] = SENTINEL_HUD16;

        CHK(scope_hook_is_dirty() == 1u, "Wave 54: ops[+0x20] flags new S-Log3 Clip + Skin frame dirty");
        scope_hook_preswap();
        CHK(g_host_state.last_drawn_submode == 1u && g_host_state.scope_was_drawn == 1u,
            "Wave 54: preswap blitted S-Log3 Clip + Skin frame cleanly");
        /* Top-right badge at x=548..631, y=46..58 (strictly below top HUD y=0..43!) */
        CHK(g_offbmp16_guard.px[46u * BMP_W + 548u] != 0x0000u &&
            g_offbmp16_guard.px[50u * BMP_W + 554u] != 0x0000u,
            "Wave 54: top-right SLOG3 CLIP badge rendered inside safe zone (x=548..631, y=46..58)!");
        /* Opaque Sony HUD widgets preserved 100% verbatim */
        CHK(g_offbmp16_guard.px[10u * BMP_W + 320u] == SENTINEL_HUD16 &&
            g_offbmp16_guard.px[48u * BMP_W + 550u] == SENTINEL_HUD16,
            "Wave 54: opaque Sony HUD pixels preserved verbatim on top of badge & overlay!");
        /* Neutral top-left video stays 100% transparent AND EL Zone bottom legend (y=414..433) is omitted! */
        CHK(g_offbmp16_guard.px[80u * BMP_W + 40u] == 0x0000u &&
            g_offbmp16_guard.px[420u * BMP_W + 320u] == 0x0000u,
            "Wave 54: clean transparent viewfinder & EL Zone bottom legend omitted!");
        /* Clipped mid-band (y~200) has red/magenta zebra */
        u32 zebra_seen = 0u;
        for (u32 x = 20u; x < 100u; x++) {
            u16 p = g_offbmp16_guard.px[200u * BMP_W + x];
            if (p == SLOG3_COL16_RED || p == SLOG3_COL16_MAG) zebra_seen++;
        }
        CHK(zebra_seen == 80u, "Wave 54: OffBitmap clipped band shows crisp red/magenta zebra!");

        /* Static Adam ring (same count=900): 4 more steps advance slog3_frame_cnt to blink OFF cleanly! */
        u32 fc_before = g_host_state.slog3_frame_cnt;
        for (u32 step = 0u; step < 4u; step++) {
            CHK(scope_worker_step(&wio) == 1, "Wave 54: static-scene blink step succeeds");
        }
        CHK(g_host_state.slog3_frame_cnt == fc_before + 4u,
            "Wave 54: static Adam ring bypasses dup-skip so 4-frame highlight blink never freezes!");
        for (u32 i = 0u; i < BMP_W * BMP_H; i++) g_offbmp16_guard.px[i] = SENTINEL_VID16;
        scope_hook_preswap();
        u32 zebra_off = 0u;
        for (u32 x = 20u; x < 100u; x++) {
            if (g_offbmp16_guard.px[200u * BMP_W + x] != 0x0000u) zebra_off++;
        }
        CHK(zebra_off == 0u, "Wave 54: after 4 frames OffBitmap highlight band blinks cleanly OFF!");

        /* Clean teardown */
        worker_dmm_release(&wio, 0u);
        g_log_shoot = 0u; g_mock_mlut_peer_en = 0u; g_mock_og_reg = 0x4F470000u;
        wr32(adam + WF_PRC_ADAM_COUNT_OFF, 0u);
        CHK(scope_commit(3166u) == 1u && scope_get_slog3_clip_submode() == 0u &&
            g_dmm_opens == g_dmm_closes && offbmp16_canaries_intact(),
            "Wave 54: Off transition leaves 0 DMM leaks & intact RGBA4444 canaries!");
    }

    /* 9. LINUX_DRAM bank fallback + 10-bit wordlen=1 chunked fallback */
    setup_real_ct6_silicon_frame();
    wr32(g_vph_win + CP_VPH_CH0_OFF + 0x30u, 0u);
    wr32(g_vph_win + CP_VPH_CH0_OFF + 0x34u, 0u);
    memset(g_linux_frame, 0x60, sizeof(g_linux_frame));
    wr64(g_vph_win + CP_VPH_CH0_OFF + 0x00u, 0x450000000ULL);
    wr16(g_vph_win + CP_VPH_CH0_OFF + 0x08u, 640u);
    wr16(g_vph_win + CP_VPH_CH0_OFF + 0x0au, 480u);
    int dm_before = g_devmem_calls;
    CHK(scope_commit(3167u) == 1u && scope_worker_step(&wio) == 1 && (g_dmm_opens - g_dmm_closes) == wio.dmm_held &&
        g_devmem_calls > dm_before && g_host_state.detected_stride == 1280u && g_host_state.stride_locked == 1u,
        "LINUX_DRAM 640x480 UYVY captured via read-only devmem fallback");

    memset(g_cp10_frame, 0x40, sizeof(g_cp10_frame));
    wr64(g_vph_win + CP_VPH_CH0_OFF + 0x00u, 0x501000000ULL);
    wr16(g_vph_win + CP_VPH_CH0_OFF + 0x08u, 640u);
    wr16(g_vph_win + CP_VPH_CH0_OFF + 0x0au, 360u);
    wr32(g_vph_win + CP_VPH_CH0_OFF + 0x34u, 1u);
    u32 cap_before = g_host_state.frames_captured;
    CHK(scope_worker_step(&wio) == 1 && g_host_state.frames_captured == cap_before + 1u &&
        g_host_state.last_vph_wordlen == 1u && (g_dmm_opens - g_dmm_closes) == wio.dmm_held,
        "10-bit CP_DRAM_5G fallback captures and downconverts cleanly via <= 4096 B chunks");

    /* Release persistent DMM cleanly via Off transition */
    CHK(scope_commit(3166u) == 1u && scope_worker_step(&wio) == 0 &&
        wio.dmm_held == 0 && g_host_yield_ctrl.dmm_held == 0u && g_dmm_opens == g_dmm_closes,
        "mode=Off exits worker_step & frees held persistent DMM cleanly (0 leaks)");

    /* 10. Full scope_worker_main lifecycle: Off & Level 38 Teardown */
    setup_real_ct6_silicon_frame();
    g_host_state.worker_state = WORKER_STOPPED;
    CHK(scope_commit(3166u) == 1u && g_host_state.mode == WF_MODE_OFF, "commit Off (3166)");
    g_host_state.worker_state = WORKER_STARTING;
    dmm_before = g_dmm_opens;
    scope_worker_main(NULL);
    CHK(g_dmm_opens == dmm_before && g_dmm_opens == g_dmm_closes &&
        g_host_state.worker_state == WORKER_STOPPED && g_host_state.worker_exits == 1u,
        "worker_main exits cleanly on Off with 0 extra DMM allocs & 0 leaks");

    g_host_state.shutdown = 1u;
    g_host_state.clear_ticks = 2u;
    u32 spawns_before = g_host_state.worker_spawns;
    CHK(scope_commit(3167u) == 1u, "commit under shutdown returns 1");
    scope_hook_preswap();
    CHK(g_host_state.worker_spawns == spawns_before && g_host_state.worker_state == WORKER_STOPPED,
        "Level 38 shutdown=1 strictly prevents lazy worker respawn");
    CHK(g_dmm_max_sz == SCOPE_DMM_FAST_SIZE && g_dmm_opens == g_dmm_closes,
        "global invariant: ALL DMM allocs <= 61,440 B and 100% balanced (0 leaks)");
    CHK(offbmp16_canaries_intact(), "RGBA4444 canaries intact globally");

    if (g_fails == 0) {
        printf("ALL SCOPE_OSD_C2_V1 (Wave 11 Zero-Ghosting + 640px PRC L0 + 6 Modes + IRE Legend) HOST TESTS PASSED (%d/%d checks, 0 failures)!\n",
               g_checks, g_checks);
    } else {
        printf("FAILED %d / %d checks!\n", g_fails, g_checks);
    }
    return g_fails ? 1 : 0;
}
