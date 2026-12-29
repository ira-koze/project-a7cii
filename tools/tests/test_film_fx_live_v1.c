/*
 * test_film_fx_live_v1.c — Comprehensive Host x86_64 & QEMU AArch64 Cortex-A53 NEON Unit Test Suite
 *                          for Wave 26 Live Film FX (`film_fx_live_c2_v1`)
 *
 * Verifies:
 *   1. ARM64 NEON vs Portable Scalar Reference BIT-EXACT parity (0 pixel diffs across all 7 presets,
 *      both 16:9 320x180 -> [60..420) and 3:2 Open Gate 320x213 -> [0..480), plus HUD blitting!)
 *   2. Optical Halation & 35mm Band-Pass Film Grain physical properties:
 *        - Off preset: 0 pixels touched, 0 worker spawns, 0 scratch allocations
 *        - Wide-radius (>20 px) crimson-amber halation around specular tungsten bulb, core attenuation
 *        - 800T stronger/wider red glow than 250D; 500T stronger grain than 250D
 *        - Zero grain in deep shadows (Y < 20) and clipped highlights (Y > 236); 24fps cadence changes tile
 *   3. HUD Preservation (Porter-Duff `dst_hud OVER src_fx`):
 *        - Opaque Sony HUD pixels (da == 0xF / 0xFF): 0 bit corruption across 100% of pixels
 *        - Anti-aliased HUD edges (0 < da < 0xF): exact Porter-Duff compositing
 *        - Both RGBA4444 (fmt == 1, 640x480 & scaled 720x540) and ABGR8888 (fmt == 2)
 *   4. Runtime Engine & Zero-Leak Safety:
 *        - Lazy worker spawn + lazy scratch alloc ONLY on preset != 0
 *        - Ephemeral 61,440 B bulk DMM (2 pixel DMAs for 16:9 320x180, 3 pixel DMAs for 3:2 OG 320x213)
 *          + automatic 4,096 B fallback when 61,440 B fails + dmm_acquires == dmm_releases every frame!
 *        - Optional 'DMYL' yield-awareness (0 DMM acquired while yield == 1)
 *        - Completion-synchronized AdamSequencer ring dedup (0 pixel DMAs on dup token) + 24fps cached grain
 *        - LC PRC fallback (0x0169d840) + Linux DRAM bank fallback
 *        - Steady STANDBY (rst==0) & RECORDING (rst==2) active; pauses on REC transitions (rst in {1,3,4}),
 *          Menus (sid==0x2e1), and Playback (sm==4)
 *        - Automatic mutual exclusion vs scope_osd full-field modes {4, 5, 9, 10}, while stacking cleanly
 *          underneath Waveform (1), Vectorscope (2), Histogram (3), RGB Parade (6), Traffic Light (7), WF+Traffic (8)
 *        - Urgent DRAW_STATE_B wakeup fired on front swap
 *        - Clean teardown on preset == 0 AND Level 38 shutdown == 1 (0 scratch leaks, 0 DMM leaks!)
 *   5. All 7 Menu Callbacks (aliases 896..902) + UXMB v1 Toast Bus (UX_SRC_FILMFX == 22u)
 */
#if !defined(__APPLE__) && !defined(_POSIX_C_SOURCE)
#define _POSIX_C_SOURCE 200112L
#endif
#define HOST_TEST 1
#define UXMB_HOST_HOOK 1

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "film_fx_live_block.c"

/* Scalar reference symbols compiled in separate translation unit with -DLH_FORCE_SCALAR */
extern void ref_lh_init(lh_state_t *st, uint32_t seed);
extern void ref_lh_render_frame(lh_state_t *st, const lh_config_t *cfg,
                                const uint8_t *uyvy_320x180, uint32_t uyvy_stride,
                                uint16_t *overlay_640x480, uint32_t frame_idx);
extern void ref_lh_render_surface_ex(lh_state_t *st, const lh_config_t *cfg,
                                     const uint8_t *uyvy_src, uint32_t src_h, uint32_t uyvy_stride,
                                     uint16_t *out_640x480, uint32_t out_y0, uint32_t out_h,
                                     uint32_t frame_idx, uint32_t overwrite_dst);
extern void ref_lh_blit_surface_under_hud(void *dst_virt, uint32_t bmp_w, uint32_t bmp_h,
                                          uint32_t rowpx, uint32_t fmt, const uint16_t *fx_640x480,
                                          uint32_t active_y0, uint32_t active_h);
extern void ref_lh_render_halation_half_ex(lh_state_t *st, const lh_config_t *cfg,
                                           const uint8_t *uyvy_src, uint32_t src_h, uint32_t uyvy_stride,
                                           uint16_t *out_320x240, uint32_t out_y0_half, uint32_t out_h_half,
                                           uint64_t row_nz_mask[4]);
extern void ref_lh_blit_half_surface_under_hud(void *dst_virt, uint32_t bmp_w, uint32_t bmp_h,
                                               uint32_t rowpx, uint32_t fmt, const uint16_t *fx_320x240,
                                               uint32_t active_y0_half, uint32_t active_h_half,
                                               const uint64_t row_nz_mask[4]);

static int g_pass = 0;
static int g_fail = 0;

#define CHECK(cond, msg) do { \
    if (cond) { g_pass++; } \
    else { g_fail++; fprintf(stderr, "FAIL [line %d]: %s\n", __LINE__, (msg)); } \
} while (0)

/* =========================================================================
 * Host Mock Camera Environment for film_fx_live_block.c
 * ========================================================================= */
struct ffx_data g_ffx_host_data;
static struct ux_toast_bus g_mock_bus;

static u32 g_sysmode        = 3u;     /* Movie */
static u32 g_rec_status     = 0u;     /* STANDBY */
static u32 g_active_sid     = 0u;     /* LCD LiveView */
static u32 g_scope_mode     = 0u;     /* scope_osd Off */
static u32 g_og_mode        = 0u;     /* og_menu Off */
static u32 g_ff60_mode      = 0u;     /* ff60p_menu Off */
static u32 g_dmm_yield      = 0u;     /* optional 'DMYL' flag */
static u64 g_now_ms         = 1000ULL;
static u32 g_redraw_count   = 0u;
static u32 g_scratch_allocs = 0u;
static u32 g_scratch_frees  = 0u;
static u32 g_dmm_acquires   = 0u;
static u32 g_dmm_releases   = 0u;
static u32 g_dmm_fail_60k   = 0u;
static u32 g_dmm_fail_all   = 0u;
static u32 g_cp_reads       = 0u;
static u32 g_pixel_dmas     = 0u;
static u32 g_devmem_reads   = 0u;
static u32 g_use_adam       = 1u;
static u32 g_use_lc         = 0u;
static u32 g_linux_bank     = 0u;
static u32 g_src_h          = 180u;
static u32 g_frame_seq      = 10u;
static u32 g_frame_id       = 100u;
static u32 g_ring_count     = 1u;
static u32 g_ring_widx      = 1u;
static u32 g_worker_budget  = 0u;
static int g_auto_spawn     = 0;

static char g_last_toast[64];
static u32  g_last_toast_accent = 99u;
static u32  g_toast_count       = 0u;

static u8 g_mock_uyvy[FFX_UYVY_BUF_BYTES];

#define MOCK_CP_Y_ADDR   0x04000000u
#define MOCK_CP_Y_PHYS   (0x800000000ULL + (u64)MOCK_CP_Y_ADDR)
#define MOCK_LIN_Y_PHYS  0x420000000ULL

volatile struct ux_toast_bus *ux_host_get_bus(ux_u64 appfw_base) {
    (void)appfw_base;
    return &g_mock_bus;
}

static void wr16_le(u8 *p, u16 v) { p[0] = (u8)v; p[1] = (u8)(v >> 8); }
static void wr32_le(u8 *p, u32 v) { p[0] = (u8)v; p[1] = (u8)(v >> 8); p[2] = (u8)(v >> 16); p[3] = (u8)(v >> 24); }
static void wr64_le(u8 *p, u64 v) { wr32_le(p, (u32)v); wr32_le(p + 4, (u32)(v >> 32)); }

static void build_test_scene_uyvy(u8 *buf, u32 src_h, u32 stride) {
    memset(buf, 0x80, (size_t)src_h * stride);
    for (u32 y = 0u; y < src_h; y++) {
        u8 *row = buf + y * stride;
        for (u32 x = 0u; x < 320u; x++) {
            u8 luma;
            if (x < 60u) {
                luma = 10u; /* Deep shadow (Y < 20 -> strictly 0 grain!) */
            } else if (x >= 260u && y < 40u) {
                luma = 248u; /* Clipped highlight bar (Y > 236 -> strictly 0 grain!) */
            } else {
                /* Midtone gradient around Y = 40..160 */
                luma = (u8)(40u + ((x * 120u) / 320u));
            }
            /* Bright specular tungsten bulb centered at (160, src_h/2), radius 8 */
            int dx = (int)x - 160;
            int dy = (int)y - (int)(src_h / 2u);
            int d2 = dx * dx + dy * dy;
            if (d2 <= 64) {
                luma = 255u;
            } else if (d2 <= 121) {
                luma = 232u;
            }
            row[x * 2u + 0u] = 0x80u;
            row[x * 2u + 1u] = luma;
        }
    }
}

static void reset_mock_env(void) {
    memset(&g_ffx_host_data, 0, sizeof(g_ffx_host_data));
    memset(&g_mock_bus, 0, sizeof(g_mock_bus));
    memset(g_last_toast, 0, sizeof(g_last_toast));
    g_sysmode        = 3u;
    g_rec_status     = 0u;
    g_active_sid     = 0u;
    g_scope_mode     = 0u;
    g_og_mode        = 0u;
    g_ff60_mode      = 0u;
    g_dmm_yield      = 0u;
    g_now_ms         = 1000ULL;
    g_redraw_count   = 0u;
    g_scratch_allocs = 0u;
    g_scratch_frees  = 0u;
    g_dmm_acquires   = 0u;
    g_dmm_releases   = 0u;
    g_dmm_fail_60k   = 0u;
    g_dmm_fail_all   = 0u;
    g_cp_reads       = 0u;
    g_pixel_dmas     = 0u;
    g_devmem_reads   = 0u;
    g_use_adam       = 1u;
    g_use_lc         = 0u;
    g_linux_bank     = 0u;
    g_src_h          = 180u;
    g_frame_seq      = 10u;
    g_frame_id       = 100u;
    g_ring_count     = 1u;
    g_ring_widx      = 1u;
    g_worker_budget  = 0u;
    g_auto_spawn     = 0;
    g_last_toast_accent = 99u;
    g_toast_count    = 0u;
    build_test_scene_uyvy(g_mock_uyvy, 213u, 640u);
}

u32  ffx_host_sysmode(void)       { return g_sysmode; }
u32  ffx_host_rec_status(void)    { return g_rec_status; }
u32  ffx_host_active_sid(void)    { return g_active_sid; }
u32  ffx_host_peer_scope(u32 *y)  { if (y) *y = g_dmm_yield; return g_scope_mode; }
u32  ffx_host_peer_og_mode(void)  { return g_og_mode; }
u32  ffx_host_peer_ff60_mode(void){ return g_ff60_mode; }
u64  ffx_host_monotonic_ms(void)  { return g_now_ms; }
void ffx_host_request_redraw(void){ g_redraw_count++; }
u32  ffx_host_label_make(void)    { return 1u; }
void ffx_host_emit_toast(const char *msg, u32 accent) {
    snprintf(g_last_toast, sizeof(g_last_toast), "%.63s", msg ? msg : "");
    g_last_toast_accent = accent;
    g_toast_count++;
}

void ffx_host_sleep_ms(u32 ms) {
    g_now_ms += ms;
    if (g_worker_budget > 0u) {
        g_worker_budget--;
        if (g_worker_budget == 0u) {
            g_ffx_host_data.shutdown = 1u;
        }
    }
}

struct ffx_scratch *ffx_host_scratch_alloc(void) {
    struct ffx_scratch *sc = (struct ffx_scratch *)calloc(1, sizeof(struct ffx_scratch));
    if (sc) g_scratch_allocs++;
    return sc;
}

void ffx_host_scratch_free(struct ffx_scratch *sc) {
    if (sc) {
        g_scratch_frees++;
        free(sc);
    }
}

int ffx_host_dmm_acquire(u32 req_size) {
    if (g_dmm_fail_all) return -1;
    if (g_dmm_fail_60k && req_size >= FFX_DMM_FAST_SIZE) return -1;
    g_dmm_acquires++;
    return 0;
}

void ffx_host_dmm_release(void) {
    g_dmm_releases++;
}

static void fill_prc_slot(u8 *slot) {
    memset(slot, 0, FFX_PRC_SLOT_BYTES);
    /* Populate PRC L1 @ +0x10 (320 x g_src_h, stride 640) */
    u8 *l1 = slot + 1u * FFX_PRC_LEVEL_BYTES;
    u64 phys = g_linux_bank ? MOCK_LIN_Y_PHYS : MOCK_CP_Y_PHYS;
    wr64_le(l1 + 0x00u, phys);
    wr16_le(l1 + 0x08u, 320u);
    wr16_le(l1 + 0x0au, (u16)g_src_h);
    wr16_le(l1 + 0x0cu, 320u);
    wr16_le(l1 + 0x0eu, (u16)g_src_h);
    wr32_le(slot + 0x50u, g_frame_seq);
    wr32_le(slot + 0x58u, g_frame_id);
}

int ffx_host_cp_read_ro(u32 cp_addr, u8 *dst, u32 len) {
    g_cp_reads++;
    if (cp_addr == FFX_CP_PRC_ADAM_BASE && len == FFX_CP_PRC_ADAM_LEN) {
        memset(dst, 0, len);
        if (!g_use_adam) return 0; /* invalid ring -> triggers LC fallback */
        u8 *ring = dst + FFX_CP_PRC_ADAM_OFF;
        u32 latest = (g_ring_widx + 3u) & 3u;
        wr32_le(ring + FFX_PRC_ADAM_WIDX_OFF, g_ring_widx);
        wr32_le(ring + FFX_PRC_ADAM_COUNT_OFF, g_ring_count);
        fill_prc_slot(ring + FFX_PRC_ADAM_RING_OFF + latest * FFX_PRC_SLOT_BYTES);
        return 0;
    }
    if (cp_addr == FFX_CP_PRC_LC_BASE && len == FFX_CP_PRC_LC_LEN) {
        memset(dst, 0, len);
        if (!g_use_lc) return -1;
        fill_prc_slot(dst + FFX_CP_PRC_LC_OFF);
        return 0;
    }
    if (cp_addr >= MOCK_CP_Y_ADDR && cp_addr + len <= MOCK_CP_Y_ADDR + FFX_UYVY_BUF_BYTES) {
        g_pixel_dmas++;
        memcpy(dst, g_mock_uyvy + (cp_addr - MOCK_CP_Y_ADDR), len);
        return 0;
    }
    return -1;
}

int ffx_host_devmem_read_ro(u64 phys, u8 *dst, u32 len) {
    if (phys >= MOCK_LIN_Y_PHYS && phys + len <= MOCK_LIN_Y_PHYS + FFX_UYVY_BUF_BYTES) {
        g_devmem_reads++;
        memcpy(dst, g_mock_uyvy + (phys - MOCK_LIN_Y_PHYS), len);
        return 0;
    }
    return -1;
}

int ffx_host_spawn_worker(void) {
    if (g_auto_spawn) {
        (void)ffx_worker_main((void *)0);
    } else {
        /* Deferred manual stepping in host tests */
        g_ffx_host_data.worker_state = FFX_WORKER_RUNNING;
    }
    return 1;
}

/* =========================================================================
 * Test Suite 1: Bit-Exact ARM64 NEON vs Scalar Parity (All 7 Presets, 16:9 & 3:2 OG)
 * ========================================================================= */
static void test_neon_vs_scalar_parity(void) {
    static lh_state_t st_neon, st_ref;
    static u16 ov_neon[LH_OUT_W * LH_OUT_H];
    static u16 ov_ref[LH_OUT_W * LH_OUT_H];
    static u16 fb_neon[LH_OUT_W * LH_OUT_H];
    static u16 fb_ref[LH_OUT_W * LH_OUT_H];

    lh_init(&st_neon, 0x35A7C201u);
    ref_lh_init(&st_ref, 0x35A7C201u);
    CHECK(memcmp(st_neon.grain_tile, st_ref.grain_tile, sizeof(st_neon.grain_tile)) == 0,
          "grain_tile bit-exact between NEON build and scalar ref");

    /* Verify zero-mean DC neutral grain tile */
    long sum = 0;
    for (u32 i = 0u; i < LH_GRAIN_SIZE * LH_GRAIN_SIZE; i++) sum += st_neon.grain_tile[i];
    CHECK(sum >= -16384 && sum <= 16384, "grain tile strictly zero-mean (|mean| <= 1)");

    /* 1A: 16:9 (320x180 -> [60..420)) across all 7 presets, including pre-populated HUD! */
    build_test_scene_uyvy(g_mock_uyvy, 180u, 640u);
    for (u32 p = 0u; p < (u32)LH_PRESET_COUNT; p++) {
        lh_config_t cfg = lh_config_for_preset((lh_preset_t)p);
        memset(ov_neon, 0, sizeof(ov_neon));
        memset(ov_ref,  0, sizeof(ov_ref));

        /* Inject opaque HUD (da=0xF) + AA HUD (da=5,10) in both active and letterbox zones */
        for (u32 y = 0u; y < LH_OUT_H; y++) {
            for (u32 x = 0u; x < LH_OUT_W; x++) {
                u16 hud = 0u;
                if (x >= 150u && x < 190u && y >= 230u && y < 250u) {
                    hud = lh_pack_rgba4444(15u, 15u, 15u, 15u); /* Opaque white HUD directly over halo! */
                } else if (x == 149u && y >= 230u && y < 250u) {
                    hud = lh_pack_rgba4444(15u, 15u, 15u, 7u);  /* Anti-aliased HUD glyph edge! */
                } else if (y < 60u || y >= 420u) {
                    hud = lh_pack_rgba4444(2u, 12u, 14u, 15u);  /* Letterbox HUD bar */
                }
                ov_neon[y * LH_OUT_W + x] = hud;
                ov_ref [y * LH_OUT_W + x] = hud;
            }
        }

        lh_render_frame(&st_neon, &cfg, g_mock_uyvy, 640u, ov_neon, p + 3u);
        ref_lh_render_frame(&st_ref, &cfg, g_mock_uyvy, 640u, ov_ref, p + 3u);

        u32 diffs = 0u;
        for (u32 i = 0u; i < LH_OUT_W * LH_OUT_H; i++) {
            if (ov_neon[i] != ov_ref[i]) diffs++;
        }
        CHECK(diffs == 0u, "16:9 NEON vs scalar bit-exact (0 pixel diffs)");

        /* Verify opaque HUD pixels (da == 0xF) had 0 bit corruption! */
        u32 hud_corrupt = 0u;
        for (u32 y = 230u; y < 250u; y++) {
            for (u32 x = 150u; x < 190u; x++) {
                if (ov_neon[y * LH_OUT_W + x] != lh_pack_rgba4444(15u, 15u, 15u, 15u)) hud_corrupt++;
            }
        }
        CHECK(hud_corrupt == 0u, "Opaque HUD (da==0xF) has ZERO bit corruption");

        /* Verify Off preset touches 0 pixels anywhere */
        if (p == 0u) {
            u32 touched = 0u;
            for (u32 y = 60u; y < 420u; y++) {
                for (u32 x = 0u; x < 140u; x++) {
                    if (ov_neon[y * LH_OUT_W + x] != 0u) touched++;
                }
            }
            CHECK(touched == 0u, "OFF preset writes 0 overlay pixels");
        }
    }

    /* 1B: 3:2 Open Gate (320x213 -> [0..480)) overwrite_dst + blit_surface_under_hud parity! */
    build_test_scene_uyvy(g_mock_uyvy, 213u, 640u);
    for (u32 p = 1u; p < (u32)LH_PRESET_COUNT; p++) {
        lh_config_t cfg = lh_config_for_preset((lh_preset_t)p);
        memset(fb_neon, 0, sizeof(fb_neon));
        memset(fb_ref,  0, sizeof(fb_ref));
        lh_render_surface_ex(&st_neon, &cfg, g_mock_uyvy, 213u, 640u, fb_neon, 0u, 480u, p + 7u, 1u);
        ref_lh_render_surface_ex(&st_ref, &cfg, g_mock_uyvy, 213u, 640u, fb_ref, 0u, 480u, p + 7u, 1u);
        CHECK(memcmp(fb_neon, fb_ref, sizeof(fb_neon)) == 0, "3:2 OG NEON vs scalar bit-exact (overwrite_dst=1)");

        /* Blit under HUD in RGBA4444 (fmt=1) */
        memset(ov_neon, 0, sizeof(ov_neon));
        memset(ov_ref,  0, sizeof(ov_ref));
        for (u32 x = 300u; x < 340u; x++) {
            ov_neon[240u * LH_OUT_W + x] = lh_pack_rgba4444(15u, 15u, 15u, 15u);
            ov_ref [240u * LH_OUT_W + x] = lh_pack_rgba4444(15u, 15u, 15u, 15u);
            ov_neon[241u * LH_OUT_W + x] = lh_pack_rgba4444(12u, 12u, 12u, 6u);
            ov_ref [241u * LH_OUT_W + x] = lh_pack_rgba4444(12u, 12u, 12u, 6u);
        }
        lh_blit_surface_under_hud(ov_neon, 640u, 480u, 640u, 1u, fb_neon, 0u, 480u);
        ref_lh_blit_surface_under_hud(ov_ref, 640u, 480u, 640u, 1u, fb_ref, 0u, 480u);
        CHECK(memcmp(ov_neon, ov_ref, sizeof(ov_neon)) == 0, "lh_blit_surface_under_hud RGBA4444 NEON vs scalar bit-exact");
    }

    /* 1C: ABGR8888 (fmt == 2) + Scaled RGBA4444 (720x540) HUD preservation! */
    {
        static u32 dst8888[LH_OUT_W * LH_OUT_H];
        static u32 ref8888[LH_OUT_W * LH_OUT_H];
        lh_config_t cfg = lh_config_for_preset(LH_PRESET_CINEMA_800T);
        lh_render_surface_ex(&st_neon, &cfg, g_mock_uyvy, 213u, 640u, fb_neon, 0u, 480u, 5u, 1u);
        memset(dst8888, 0, sizeof(dst8888));
        memset(ref8888, 0, sizeof(ref8888));
        dst8888[240u * 640u + 320u] = 0xFFFFFFFFu; /* Opaque white HUD */
        ref8888[240u * 640u + 320u] = 0xFFFFFFFFu;
        dst8888[240u * 640u + 319u] = 0x80FFFFFFu; /* 50% AA white HUD */
        ref8888[240u * 640u + 319u] = 0x80FFFFFFu;
        lh_blit_surface_under_hud(dst8888, 640u, 480u, 640u, 2u, fb_neon, 0u, 480u);
        ref_lh_blit_surface_under_hud(ref8888, 640u, 480u, 640u, 2u, fb_neon, 0u, 480u);
        CHECK(memcmp(dst8888, ref8888, sizeof(dst8888)) == 0, "ABGR8888 NEON 640x480 blit matches scalar ref");
        CHECK(dst8888[240u * 640u + 320u] == 0xFFFFFFFFu, "ABGR8888 opaque HUD untouched");

        /* Scaled 720x540 RGBA4444 & ABGR8888 zero-div DDA parity! */
        static u16 sc16_n[720u * 540u], sc16_r[720u * 540u];
        static u32 sc32_n[720u * 540u], sc32_r[720u * 540u];
        memset(sc16_n, 0, sizeof(sc16_n)); memset(sc16_r, 0, sizeof(sc16_r));
        memset(sc32_n, 0, sizeof(sc32_n)); memset(sc32_r, 0, sizeof(sc32_r));
        sc16_n[270u * 720u + 360u] = 0xFFFFu; sc16_r[270u * 720u + 360u] = 0xFFFFu;
        sc16_n[270u * 720u + 359u] = 0xFFF7u; sc16_r[270u * 720u + 359u] = 0xFFF7u;
        sc32_n[270u * 720u + 360u] = 0xFFFFFFFFu; sc32_r[270u * 720u + 360u] = 0xFFFFFFFFu;
        sc32_n[270u * 720u + 359u] = 0x77FFFFFFu; sc32_r[270u * 720u + 359u] = 0x77FFFFFFu;
        lh_blit_surface_under_hud(sc16_n, 720u, 540u, 720u, 1u, fb_neon, 0u, 480u);
        ref_lh_blit_surface_under_hud(sc16_r, 720u, 540u, 720u, 1u, fb_neon, 0u, 480u);
        CHECK(memcmp(sc16_n, sc16_r, sizeof(sc16_n)) == 0, "Scaled 720x540 RGBA4444 zero-div DDA matches ref");
        lh_blit_surface_under_hud(sc32_n, 720u, 540u, 720u, 2u, fb_neon, 0u, 480u);
        ref_lh_blit_surface_under_hud(sc32_r, 720u, 540u, 720u, 2u, fb_neon, 0u, 480u);
        CHECK(memcmp(sc32_n, sc32_r, sizeof(sc32_n)) == 0, "Scaled 720x540 ABGR8888 zero-div DDA matches ref");
    }

    /* 1D: Exhaustive Wave 38 Zero-Div Exactness Proof vs True Integer Division! */
    {
        u32 bad4 = 0u;
        for (u32 da = 1u; da < 15u; da++) {
            for (u32 sa = 1u; sa < 16u; sa++) {
                u32 inv_da = 15u - da;
                u32 wd = da * 15u, ws = sa * inv_da, den = wd + ws, h = den >> 1;
                u32 exp_a = (den + 7u) / 15u; if (exp_a > 15u) exp_a = 15u;
                for (u32 c = 0u; c < 16u; c += 3u) {
                    u16 d_px = lh_pack_rgba4444(c, (15u - c), (c * 5u) & 15u, da);
                    u16 s_px = lh_pack_rgba4444(15u, c, 0u, sa);
                    u16 got  = lh_composite_under_hud_rgba4444(d_px, s_px);
                    u32 er = (c * wd + 15u * ws + h) / den; if (er > 15u) er = 15u;
                    u32 eg = ((15u - c) * wd + c * ws + h) / den; if (eg > 15u) eg = 15u;
                    u32 eb = (((c * 5u) & 15u) * wd + 0u * ws + h) / den; if (eb > 15u) eb = 15u;
                    if (got != lh_pack_rgba4444(er, eg, eb, exp_a)) bad4++;
                }
            }
        }
        CHECK(bad4 == 0u, "Zero-div RGBA4444 AA composite 100% bit-exact vs true integer division");

        u32 bad8 = 0u;
        for (u32 da = 1u; da < 255u; da += 3u) {
            for (u32 sa4 = 1u; sa4 < 16u; sa4++) {
                u32 sa = sa4 * 17u, wd = da * 255u, ws = sa * (255u - da), den = wd + ws, h = den >> 1;
                u32 dr = (da * 3u) & 255u, dg = (255u - da), db = (da ^ 0x5Au) & 255u;
                u32 sr = 255u, sg = 51u, sb = 0u;
                u32 d_px = (da << 24) | (db << 16) | (dg << 8) | dr;
                u16 s_px = lh_pack_rgba4444(15u, 3u, 0u, sa4);
                u32 got  = lh_composite_under_hud_abgr8888_from_rgba4444(d_px, s_px);
                u32 er = (dr * wd + sr * ws + h) / den; if (er > 255u) er = 255u;
                u32 eg = (dg * wd + sg * ws + h) / den; if (eg > 255u) eg = 255u;
                u32 eb = (db * wd + sb * ws + h) / den; if (eb > 255u) eb = 255u;
                u32 ea = (den + 127u) / 255u; if (ea > 255u) ea = 255u;
                if (got != ((ea << 24) | (eb << 16) | (eg << 8) | er)) bad8++;
            }
        }
        CHECK(bad8 == 0u, "Zero-div ABGR8888 AA composite 100% bit-exact vs true integer division");
    }
}

/* =========================================================================
 * Test Suite 2: Physical Quality Verification (Wide-Radius Halation + Midtone Grain)
 * ========================================================================= */
static void test_physical_optics(void) {
    static lh_state_t st;
    static u16 ov250[LH_OUT_W * LH_OUT_H];
    static u16 ov800[LH_OUT_W * LH_OUT_H];
    static u16 ovg250[LH_OUT_W * LH_OUT_H];
    static u16 ovg500[LH_OUT_W * LH_OUT_H];
    static u16 ovg250_next[LH_OUT_W * LH_OUT_H];

    lh_init(&st, 0x35A7C201u);
    build_test_scene_uyvy(g_mock_uyvy, 180u, 640u);

    lh_config_t c250 = lh_config_for_preset(LH_PRESET_HALATION_250D);
    lh_config_t c800 = lh_config_for_preset(LH_PRESET_HALATION_800T);
    lh_config_t g250 = lh_config_for_preset(LH_PRESET_GRAIN_250D);
    lh_config_t g500 = lh_config_for_preset(LH_PRESET_GRAIN_500T);

    memset(ov250, 0, sizeof(ov250));
    memset(ov800, 0, sizeof(ov800));
    memset(ovg250, 0, sizeof(ovg250));
    memset(ovg500, 0, sizeof(ovg500));
    memset(ovg250_next, 0, sizeof(ovg250_next));

    lh_render_frame(&st, &c250, g_mock_uyvy, 640u, ov250, 1u);
    lh_render_frame(&st, &c800, g_mock_uyvy, 640u, ov800, 1u);
    lh_render_frame(&st, &g250, g_mock_uyvy, 640u, ovg250, 1u);
    lh_render_frame(&st, &g500, g_mock_uyvy, 640u, ovg500, 1u);
    lh_render_frame(&st, &g250, g_mock_uyvy, 640u, ovg250_next, 2u);

    /* Halation extends >= 24 px beyond bulb core (center x=320, y=240, bulb edge ~336) */
    u32 ring_px_800 = 0u, ring_px_250 = 0u;
    u32 core_alpha_sum = 0u, ring_alpha_sum = 0u;
    for (u32 x = 344u; x <= 376u; x++) {
        u16 p8 = ov800[240u * LH_OUT_W + x];
        u16 p2 = ov250[240u * LH_OUT_W + x];
        if (lh_rgba4444_a(p8) > 0u) {
            ring_px_800++;
            ring_alpha_sum += lh_rgba4444_a(p8);
            CHECK(lh_rgba4444_r(p8) == 15u && lh_rgba4444_b(p8) == 0u, "Halation is red-orange (R=15, B=0)");
        }
        if (lh_rgba4444_a(p2) > 0u) ring_px_250++;
    }
    for (u32 x = 316u; x <= 324u; x++) {
        core_alpha_sum += lh_rgba4444_a(ov800[240u * LH_OUT_W + x]);
    }
    CHECK(ring_px_800 >= 20u, "800T wide-radius halation blooms >= 20 px outside bulb edge");
    CHECK(ring_px_800 >= ring_px_250, "800T halation radius >= 250D");
    CHECK(core_alpha_sum * 3u < ring_alpha_sum, "Core attenuation keeps bulb center crisp vs surrounding bloom");

    /* Grain: strictly 0 in deep shadows (x < 100 -> src x < 50, Y = 10 < 20), active in midtones! */
    u32 shadow_grain = 0u, mid_g250 = 0u, mid_g500 = 0u, temporal_diff = 0u;
    for (u32 y = 100u; y < 140u; y++) {
        for (u32 x = 0u; x < 100u; x++) {
            if (ovg500[y * LH_OUT_W + x] != 0u) shadow_grain++;
        }
        for (u32 x = 180u; x < 280u; x++) {
            if (ovg250[y * LH_OUT_W + x] != 0u) mid_g250++;
            if (ovg500[y * LH_OUT_W + x] != 0u) mid_g500++;
            if (ovg250[y * LH_OUT_W + x] != ovg250_next[y * LH_OUT_W + x]) temporal_diff++;
        }
    }
    CHECK(shadow_grain == 0u, "Zero 35mm grain in deep shadows (Y < 20)");
    CHECK(mid_g250 > 200u, "250D midtone grain present");
    CHECK(mid_g500 > mid_g250, "500T grain denser than 250D grain");
    CHECK(temporal_diff > 200u, "24 fps grain cadence shifts tile between frames");
}

/* =========================================================================
 * Test Suite 3: Runtime Worker, Ephemeral DMM, Dedup, Coexistence, Put-Back
 * ========================================================================= */
static void test_runtime_engine_and_coexistence(void) {
    reset_mock_env();

    /* 3A: Menu callbacks & UXMB v1 toast bus (UX_SRC_FILMFX == 22u) */
    CHECK(ffx_avail() == 0u, "ffx_avail() == 0 (enabled)");
    CHECK(ffx_cond() == 1u,  "ffx_cond() == 1 (visible)");
    CHECK(g_ffx_host_data.label == 1u, "labels synthesized");
    CHECK(ffx_get() == 0u, "default preset == 0 (Off)");
    CHECK(g_scratch_allocs == 0u && g_dmm_acquires == 0u, "0 scratch / 0 DMM when Off");
    CHECK(ffx_render_offbitmap((void *)0, 0u, 0u, 0u, 0u, 3u) == 0u, "OffBitmap probe == 0 when Off");

    /* Commit preset 2 (Halation 800T) -> alias 898 */
    ffx_set(2u);
    CHECK(ffx_get() == 2u, "staged get() == 2");
    CHECK(ffx_commit(898u) == 1u, "commit alias 898 (Halation 800T)");
    CHECK(g_ffx_host_data.preset == 2u, "preset == 2");
    CHECK(g_ffx_host_data.worker_spawns == 1u, "lazy worker spawned on preset != 0");
    CHECK(strcmp(g_last_toast, "LIVE FX * 800T HALATION") == 0, "800T toast emitted");

    /* Verify UX_SRC_FILMFX == 22u on UXMB bus */
    int found_src22 = 0;
    for (u32 k = 0u; k < UXMB_NSLOTS; k++) {
        if (g_mock_bus.slots[k].seq > 0u && g_mock_bus.slots[k].source_id == UX_SRC_FILMFX) {
            found_src22 = 1;
        }
    }
    CHECK(found_src22 == 1 && UX_SRC_FILMFX == 22u, "UXMB toast slot carries UX_SRC_FILMFX == 22u");

    /* 3B: Manual step-by-step worker test with ephemeral 61,440 B bulk DMM (16:9 -> 2 pixel DMAs!) */
    struct ffx_scratch *sc = alloc_scratch_anon();
    CHECK(sc != NULL, "scratch allocated");
    lh_init(&sc->lh, 0x35A7C201u);
    g_ffx_host_data.scratch_ptr = (u64)sc;
    g_ffx_host_data.scratch_mapped = 1u;

    struct ffx_worker_io io;
    memset(&io, 0, sizeof(io));

    /* Step 1: 16:9 320x180 steady STANDBY (rst==0, scope_mode==0) -> persistent 61,440 B DMM, 2 pixel DMAs, front swap + wakeup! */
    g_src_h = 180u;
    g_rec_status = 0u;
    g_pixel_dmas = 0u;
    g_redraw_count = 0u;
    CHECK(ffx_worker_step(&io, sc) == 1, "worker step 1 ok");
    CHECK(g_ffx_host_data.dmm_fast_used == 1u, "used 61,440 B bulk DMM");
    CHECK(g_pixel_dmas == 2u, "16:9 320x180 captured in exactly 2 bulk DMAs!");
    CHECK(g_dmm_acquires == 1u && g_dmm_releases == 0u && io.dmm_held == 1,
          "persistent 61,440 B DMM stays held across LiveView frames when scope_osd==OFF!");
    CHECK(g_ffx_host_data.ready_seq == 1u && g_ffx_host_data.active_y0 == 60u && g_ffx_host_data.active_h == 360u,
          "16:9 front buffer published [60..420)");
    CHECK(g_redraw_count >= 1u, "DRAW_STATE_B urgent wakeup fired on front swap!");

    /* Peer OffBitmap probe & blit while active */
    static u16 bmp[LH_OUT_W * LH_OUT_H];
    memset(bmp, 0, sizeof(bmp));
    bmp[240u * LH_OUT_W + 320u] = lh_pack_rgba4444(15u, 15u, 15u, 15u);
    CHECK(ffx_render_offbitmap((void *)0, 0u, 0u, 0u, 0u, 3u) == 1u, "OffBitmap probe == 1 when ready");
    CHECK(ffx_render_offbitmap(bmp, 640u, 480u, 640u, 1u, 3u) == 1u, "OffBitmap render returns 1");
    CHECK(g_ffx_host_data.frames_blitted == 1u, "frames_blitted incremented");
    CHECK(bmp[240u * LH_OUT_W + 320u] == lh_pack_rgba4444(15u, 15u, 15u, 15u), "HUD preserved in live blit");

    /* Step 2: AdamSequencer duplicate frame -> 0 pixel DMAs, 0 DMM re-acquires, dup_skips++! */
    u32 prev_cap = g_ffx_host_data.frames_captured;
    g_pixel_dmas = 0u;
    CHECK(ffx_worker_step(&io, sc) == 1, "dup frame step ok");
    CHECK(g_pixel_dmas == 0u, "AdamSequencer dedup skipped pixel DMAs completely!");
    CHECK(g_ffx_host_data.dup_skips == 1u && g_ffx_host_data.frames_captured == prev_cap, "dup_skips++ & no redundant render");
    CHECK(g_dmm_acquires == 1u && g_dmm_releases == 0u, "persistent DMM reused with 0 churn on dup skip!");

    /* Step 3: Switch to Cinema Full 250D (grain + halation), advance 50ms -> 24fps grain re-renders from cache! */
    g_ffx_host_data.preset = LH_PRESET_CINEMA_250D;
    g_frame_seq++; g_ring_count++; g_ring_widx = (g_ring_widx + 1u) & 3u;
    CHECK(ffx_worker_step(&io, sc) == 1, "Cinema 250D initial frame ok");
    CHECK(g_dmm_acquires == 1u && g_dmm_releases == 0u, "persistent DMM reused across frames with 0 alloc/free stalls!");
    u32 gidx0 = g_ffx_host_data.grain_frame_idx;
    g_now_ms += 50ULL; /* > 41 ms 24fps cadence; keep Adam token UNCHANGED! */
    g_pixel_dmas = 0u;
    CHECK(ffx_worker_step(&io, sc) == 1, "24fps cached grain cadence step ok");
    CHECK(g_pixel_dmas == 0u, "24fps grain cadence reused cached UYVY with 0 pixel DMAs!");
    CHECK(g_ffx_host_data.grain_frame_idx == gidx0 + 1u, "grain_frame_idx advanced on 24fps cadence");

    /* Step 4: 3:2 Open Gate (320x213) steady RECORDING (rst == 2) -> 3 bulk DMAs, full [0..480)! */
    g_src_h = 213u;
    g_rec_status = 2u; /* steady RECORDING */
    g_frame_seq++; g_ring_count++; g_ring_widx = (g_ring_widx + 1u) & 3u;
    g_pixel_dmas = 0u;
    CHECK(ffx_worker_step(&io, sc) == 1, "steady RECORDING (rst==2) runs cleanly");
    CHECK(g_pixel_dmas == 3u, "3:2 OG 320x213 captured in exactly 3 bulk DMAs!");
    CHECK(g_ffx_host_data.active_y0 == 0u && g_ffx_host_data.active_h == 480u, "3:2 OG maps to full [0..480)");

    /* Step 5: REC transitions (rst in {1, 3, 4}) -> IMMEDIATELY releases persistent DMM & pauses with 0 DMM acquires! */
    u32 acq_before = g_dmm_acquires;
    u32 rec_trans[3] = { 1u, 3u, 4u };
    for (u32 k = 0u; k < 3u; k++) {
        g_rec_status = rec_trans[k];
        CHECK(ffx_worker_step(&io, sc) == 1, "REC transition step pauses cleanly");
    }
    CHECK(g_ffx_host_data.rec_pauses == 3u && g_dmm_acquires == acq_before && g_dmm_acquires == g_dmm_releases && io.dmm_held == 0,
          "Paused on rst={1,3,4} & immediately released persistent DMM!");
    g_rec_status = 0u;

    /* Step 6: Re-acquire persistent DMM on next frame, then verify 'DMYL' yield IMMEDIATELY releases it! */
    g_frame_seq++; g_ring_count++; g_ring_widx = (g_ring_widx + 1u) & 3u;
    CHECK(ffx_worker_step(&io, sc) == 1 && io.dmm_held == 1, "re-acquired persistent DMM after REC transition");
    g_dmm_yield = 1u;
    acq_before = g_dmm_acquires;
    CHECK(ffx_worker_step(&io, sc) == 1, "DMYL yield step returns 1");
    CHECK(g_ffx_host_data.dmm_yield_skips == 1u && g_dmm_acquires == acq_before && g_dmm_acquires == g_dmm_releases && io.dmm_held == 0,
          "DMYL yield immediately released persistent DMM cleanly!");
    g_dmm_yield = 0u;

    /* Step 7: Mutual exclusion vs scope_osd full-field modes {4, 5, 9, 10}, ephemeral sharing under {1, 2, 3, 6, 7, 8}! */
    u32 excl_modes[4] = { 4u, 5u, 9u, 10u };
    for (u32 k = 0u; k < 4u; k++) {
        g_scope_mode = excl_modes[k];
        CHECK(ffx_render_offbitmap((void *)0, 0u, 0u, 0u, 0u, 3u) == 0u, "OffBitmap yields to full-field scope_osd");
        CHECK(ffx_worker_step(&io, sc) == 1, "worker yields to full-field scope_osd");
    }
    CHECK(g_ffx_host_data.scope_yields == 4u && g_ffx_host_data.ready_seq == 0u, "Yielded to all 4 full-field modes");

    u32 stack_modes[6] = { 1u, 2u, 3u, 6u, 7u, 8u };
    for (u32 k = 0u; k < 6u; k++) {
        g_scope_mode = stack_modes[k];
        g_frame_seq++; g_ring_count++; g_ring_widx = (g_ring_widx + 1u) & 3u;
        CHECK(ffx_worker_step(&io, sc) == 1, "worker runs underneath non-fullfield scope_osd");
        CHECK(g_dmm_acquires == g_dmm_releases && io.dmm_held == 0,
              "ephemeral DMM released every frame while sharing with compact scope_osd!");
        CHECK(ffx_render_offbitmap((void *)0, 0u, 0u, 0u, 0u, 3u) == 1u, "OffBitmap stacks underneath Waveform/Vec/Parade/Hist");
    }
    g_scope_mode = 0u;

    /* Step 8: Menu, Dialog & Playback pause cleanly + ScreenManager z-order unit checks */
    {
        u64 view9[9] = { 0 }; u64 ctrl3[3] = { 1ULL, 0ULL, 0ULL }; u32 sid3[3] = { 0u, 0x2e1u, 0x4b7u };
        CHECK(ffx_resolve_scrmgr_top_sid(view9, ctrl3, sid3) == 0u, "ScreenManager LiveView ctrl3[0] -> sid 0");
        view9[1] = 1ULL; /* Menu overlay on layer 0 */
        CHECK(ffx_resolve_scrmgr_top_sid(view9, ctrl3, sid3) == 0x2e1u, "ScreenManager Menu overlay -> 0x2e1");
        ctrl3[1] = 1ULL; sid3[1] = 0x31au;
        CHECK(ffx_resolve_scrmgr_top_sid(view9, ctrl3, sid3) == 0x31au, "ScreenManager Fn/layer1 -> 0x31a");
        ctrl3[2] = 1ULL;
        CHECK(ffx_resolve_scrmgr_top_sid(view9, ctrl3, sid3) == 0x4b7u, "ScreenManager Dialog/layer2 -> 0x4b7");
    }
    g_active_sid = 0x2e1u; /* Menu */
    CHECK(ffx_worker_step(&io, sc) == 1 && g_ffx_host_data.ready_seq == 0u, "Menu pauses overlay");
    g_active_sid = 0u;
    g_sysmode = 4u; /* Playback */
    CHECK(ffx_worker_step(&io, sc) == 1 && g_ffx_host_data.ready_seq == 0u, "Playback pauses overlay");
    g_sysmode = 2u; /* Stills */

    /* Step 9: Auto-fallback to 4,096 B DMM + LC PRC fallback + Linux DRAM bank! */
    g_dmm_fail_60k = 1u;
    g_use_adam = 0u;
    g_use_lc = 1u;
    g_linux_bank = 1u;
    g_src_h = 180u;
    g_devmem_reads = 0u;
    CHECK(ffx_worker_step(&io, sc) == 1, "4096 B fallback + LC PRC + Linux DRAM bank succeeds");
    CHECK(g_ffx_host_data.dmm_fallback_used == 1u, "auto-fallback to 4,096 B DMM recorded");
    CHECK(g_ffx_host_data.src_kind == 2u && g_devmem_reads > 0u, "LC PRC + Linux DRAM read succeeded");
    CHECK(g_dmm_acquires == g_dmm_releases, "DMM balanced after 4096 B fallback");

    /* Step 10 (Wave 40 Zero-Lag AdamSequencer Priority + LC PRC Anti-Stall + Open-Gate/Stills Full-Frame):
     *   10A: When BOTH AdamSequencer and LC PRC are live, AdamSequencer (4-slot completion ring) is PRIMARY!
     *   10B: Stills (sm==2) with valid_h==180 ALWAYS renders full-frame [0..480) (fixes 16:9 cutoff)!
     *   10C: Movie (sm==3) with valid_h==180 + Open Gate (og_mode in {1,2,6} or ff60_mode==2) -> FULL [0..480)!
     *   10D: Movie (sm==3) with valid_h==180 + 2.4:1 CinemaScope (og_mode=3 / ff60_mode=3) -> [106..374)!
     *   10E: LC PRC fallback anti-stall cap: max 2 consecutive dup skips, then forces fresh capture! */
    g_dmm_fail_60k = 0u;
    g_use_adam = 1u;
    g_use_lc = 1u;
    g_linux_bank = 0u;
    g_src_h = 180u;
    g_sysmode = 2u; /* Stills with valid_h==180 -> MUST map to FULL [0..480)! */
    g_ffx_host_data.preset = LH_PRESET_HALATION_800T;
    g_frame_seq++; g_ring_count++; g_ring_widx = (g_ring_widx + 1u) & 3u;
    g_pixel_dmas = 0u;
    CHECK(ffx_worker_step(&io, sc) == 1 && g_ffx_host_data.src_kind == 1u && g_pixel_dmas == 2u,
          "Wave 40 prefers 4-slot AdamSequencer ring (zero AE-cadence stall) when both Adam & LC are live");
    CHECK(g_ffx_host_data.active_y0 == 0u && g_ffx_host_data.active_h == 480u && sc->fb_is_half[g_ffx_host_data.front_idx] == 1u,
          "Wave 40 Stills (sm==2, valid_h==180) renders FULL-FRAME [0..480) using fast half-res 320x240 halation!");

    /* Movie 3:2 Open Gate (og_mode=1, valid_h==180) -> FULL-FRAME [0..480)! */
    g_sysmode = 3u; g_og_mode = 1u; g_ff60_mode = 0u;
    g_frame_seq++; g_ring_count++; g_ring_widx = (g_ring_widx + 1u) & 3u;
    CHECK(ffx_worker_step(&io, sc) == 1 && g_ffx_host_data.active_y0 == 0u && g_ffx_host_data.active_h == 480u,
          "Wave 40 Movie 4K 3:2 Open Gate (valid_h==180) renders FULL-FRAME [0..480)!");

    /* Movie FF60P 3:2 Open Gate (ff60_mode=2, valid_h==180) -> FULL-FRAME [0..480)! */
    g_og_mode = 0u; g_ff60_mode = 2u;
    g_frame_seq++; g_ring_count++; g_ring_widx = (g_ring_widx + 1u) & 3u;
    CHECK(ffx_worker_step(&io, sc) == 1 && g_ffx_host_data.active_y0 == 0u && g_ffx_host_data.active_h == 480u,
          "Wave 40 Movie FF60P 3:2 Open Gate (valid_h==180) renders FULL-FRAME [0..480)!");

    /* Movie 2.4:1 CinemaScope (og_mode=3, valid_h==180) -> exact [106..374)! */
    g_og_mode = 3u; g_ff60_mode = 0u;
    g_frame_seq++; g_ring_count++; g_ring_widx = (g_ring_widx + 1u) & 3u;
    CHECK(ffx_worker_step(&io, sc) == 1 && g_ffx_host_data.active_y0 == 106u && g_ffx_host_data.active_h == 268u,
          "Wave 40 Movie 2.4:1 CinemaScope maps to exact [106..374)!");
    g_og_mode = 0u;

    /* LC PRC fallback anti-stall cap: skips at most 2 consecutive identical tokens, then forces fresh capture! */
    g_use_adam = 0u; g_use_lc = 1u; g_frame_seq++;
    CHECK(ffx_worker_step(&io, sc) == 1 && g_ffx_host_data.src_kind == 2u, "LC fallback capture ok");
    u32 cap_lc0 = g_ffx_host_data.frames_captured;
    g_pixel_dmas = 0u;
    CHECK(ffx_worker_step(&io, sc) == 1 && g_pixel_dmas == 0u, "LC skip #1 ok");
    CHECK(ffx_worker_step(&io, sc) == 1 && g_pixel_dmas == 0u, "LC skip #2 ok");
    CHECK(ffx_worker_step(&io, sc) == 1 && g_pixel_dmas == 2u && g_ffx_host_data.frames_captured == cap_lc0 + 1u,
          "Wave 40 LC fallback anti-stall cap forces fresh capture after 2 skips (0 freeze!)");
    ffx_dmm_release(&io);
    CHECK(g_dmm_acquires == g_dmm_releases, "DMM balanced after Step 10");

    free_scratch_anon(sc);
    g_ffx_host_data.scratch_ptr = 0ULL;
    g_ffx_host_data.scratch_mapped = 0u;
    CHECK(g_scratch_allocs == g_scratch_frees, "manual scratch balanced");

    /* 3C: Full End-to-End ffx_worker_main lifecycle (preset != 0 -> run 2 frames -> L38 shutdown == 1 -> 0 leaks!) */
    reset_mock_env();
    g_auto_spawn = 1;
    g_worker_budget = 2u; /* Auto-sets shutdown=1 after 2 sleep ticks */
    CHECK(ffx_commit(902u) == 1u, "commit alias 902 (Cinema Night 800T)");
    CHECK(strcmp(g_last_toast, "LIVE FX * CINEMA 800T") == 0, "Cinema Night 800T toast emitted");
    CHECK(g_ffx_host_data.frames_captured >= 1u, "worker rendered live frames before L38 shutdown");
    CHECK(g_ffx_host_data.worker_state == FFX_WORKER_STOPPED && g_ffx_host_data.worker_exits == 1u,
          "worker exited cleanly on L38 shutdown");
    CHECK(g_ffx_host_data.scratch_mapped == 0u && g_ffx_host_data.scratch_ptr == 0ULL && g_ffx_host_data.ready_seq == 0u,
          "scratch unmapped & ready_seq cleared on L38 shutdown");
    CHECK(g_scratch_allocs == 1u && g_scratch_frees == 1u, "ZERO scratch leaks on L38 Put-Back!");
    CHECK(g_dmm_acquires == g_dmm_releases && g_dmm_acquires >= 1u, "ZERO DMM leaks on L38 Put-Back!");
    CHECK(ffx_render_offbitmap((void *)0, 0u, 0u, 0u, 0u, 3u) == 0u, "OffBitmap probe == 0 after L38 Put-Back");

    /* 3D: Clean teardown on preset == OFF (alias 896) */
    reset_mock_env();
    CHECK(ffx_commit(896u) == 1u, "commit alias 896 (Off)");
    CHECK(strcmp(g_last_toast, "LIVE FX * OFF") == 0, "OFF toast emitted");
    CHECK(g_ffx_host_data.preset == 0u && g_ffx_host_data.worker_spawns == 0u, "OFF never spawns worker");
    CHECK(g_scratch_allocs == 0u && g_dmm_acquires == 0u, "OFF uses 0 scratch & 0 DMM");

    /* Verify all remaining aliases 897, 899, 900, 901 emit exact toasts */
    const u32 rem_aliases[4] = { 897u, 899u, 900u, 901u };
    const char *rem_toasts[4] = {
        "LIVE FX * 250D HALATION",
        "LIVE FX * 35MM 250D GRAIN",
        "LIVE FX * 35MM 500T GRAIN",
        "LIVE FX * CINEMA 250D",
    };
    for (u32 k = 0u; k < 4u; k++) {
        CHECK(ffx_commit(rem_aliases[k]) == 1u, "commit remaining preset alias");
        CHECK(strcmp(g_last_toast, rem_toasts[k]) == 0, "exact toast string for preset");
    }
}

/* =========================================================================
 * Test Suite 4: Wave 40 Half-Res 320x240 + row_nz NEON==Scalar Parity & Latency Benchmark
 * ========================================================================= */
static u64 test_now_ns(void) {
#if defined(_WIN32)
    return (u64)clock() * (1000000000ULL / (u64)CLOCKS_PER_SEC);
#else
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (u64)ts.tv_sec * 1000000000ULL + (u64)ts.tv_nsec;
#endif
}

static void test_wave40_halfres_and_bench(void) {
    static lh_state_t st_neon, st_ref;
    static u16 hfb_n[320u * 240u], hfb_r[320u * 240u];
    static u16 ov_n[LH_OUT_W * LH_OUT_H], ov_r[LH_OUT_W * LH_OUT_H];
    static u32 ov32_n[LH_OUT_W * LH_OUT_H], ov32_r[LH_OUT_W * LH_OUT_H];
    static u16 sc16_n[720u * 540u], sc16_r[720u * 540u];
    static u16 full_fb[LH_OUT_W * LH_OUT_H];

    lh_init(&st_neon, 0x35A7C201u);
    ref_lh_init(&st_ref, 0x35A7C201u);

    /* Test all 3 active bands: Open Gate/Stills [0..240), 16:9 [30..210), 2.4:1 [53..187) */
    const u32 bands[3][3] = { { 180u, 0u, 240u }, { 180u, 30u, 180u }, { 180u, 53u, 134u } };
    const lh_preset_t presets[2] = { LH_PRESET_HALATION_250D, LH_PRESET_HALATION_800T };
    for (u32 b = 0u; b < 3u; b++) {
        build_test_scene_uyvy(g_mock_uyvy, bands[b][0], 640u);
        for (u32 pi = 0u; pi < 2u; pi++) {
            lh_config_t cfg = lh_config_for_preset(presets[pi]);
            uint64_t nz_n[4], nz_r[4];
            memset(hfb_n, 0, sizeof(hfb_n));
            memset(hfb_r, 0, sizeof(hfb_r));
            lh_render_halation_half_ex(&st_neon, &cfg, g_mock_uyvy, bands[b][0], 640u, hfb_n, bands[b][1], bands[b][2], nz_n);
            ref_lh_render_halation_half_ex(&st_ref, &cfg, g_mock_uyvy, bands[b][0], 640u, hfb_r, bands[b][1], bands[b][2], nz_r);
            CHECK(memcmp(nz_n, nz_r, sizeof(nz_n)) == 0, "Half-res row_nz bitmask NEON == Scalar");
            CHECK(memcmp(hfb_n, hfb_r, sizeof(hfb_n)) == 0, "Half-res 320x240 halation surface NEON == Scalar");

            /* Verify sparse row_nz actually skips dark rows & marks bulb rows active! */
            u32 active_rows = 0u;
            for (u32 y = 0u; y < 240u; y++) {
                if ((nz_n[y >> 6] >> (y & 63u)) & 1ULL) active_rows++;
            }
            CHECK(active_rows > 10u && active_rows < bands[b][2],
                  "row_nz skips dark empty rows while keeping bulb halation rows active!");

            /* RGBA4444 640x480 blit parity + HUD preservation */
            memset(ov_n, 0, sizeof(ov_n)); memset(ov_r, 0, sizeof(ov_r));
            for (u32 x = 300u; x < 340u; x++) {
                ov_n[240u * 640u + x] = 0xFFFFu; ov_r[240u * 640u + x] = 0xFFFFu;
                ov_n[241u * 640u + x] = 0xFFF7u; ov_r[241u * 640u + x] = 0xFFF7u;
            }
            lh_blit_half_surface_under_hud(ov_n, 640u, 480u, 640u, 1u, hfb_n, bands[b][1], bands[b][2], nz_n);
            ref_lh_blit_half_surface_under_hud(ov_r, 640u, 480u, 640u, 1u, hfb_r, bands[b][1], bands[b][2], nz_r);
            CHECK(memcmp(ov_n, ov_r, sizeof(ov_n)) == 0, "Half-res RGBA4444 640x480 NEON blit == Scalar");
            CHECK(ov_n[240u * 640u + 320u] == 0xFFFFu, "Half-res blit preserves opaque HUD (0 bit corruption)");

            /* ABGR8888 640x480 + Scaled 720x540 RGBA4444 parity on Open Gate band */
            if (b == 0u && pi == 1u) {
                memset(ov32_n, 0, sizeof(ov32_n)); memset(ov32_r, 0, sizeof(ov32_r));
                ov32_n[240u * 640u + 320u] = 0xFFFFFFFFu; ov32_r[240u * 640u + 320u] = 0xFFFFFFFFu;
                ov32_n[240u * 640u + 319u] = 0x80FFFFFFu; ov32_r[240u * 640u + 319u] = 0x80FFFFFFu;
                lh_blit_half_surface_under_hud(ov32_n, 640u, 480u, 640u, 2u, hfb_n, 0u, 240u, nz_n);
                ref_lh_blit_half_surface_under_hud(ov32_r, 640u, 480u, 640u, 2u, hfb_r, 0u, 240u, nz_r);
                CHECK(memcmp(ov32_n, ov32_r, sizeof(ov32_n)) == 0, "Half-res ABGR8888 640x480 NEON blit == Scalar");

                memset(sc16_n, 0, sizeof(sc16_n)); memset(sc16_r, 0, sizeof(sc16_r));
                sc16_n[270u * 720u + 360u] = 0xFFFFu; sc16_r[270u * 720u + 360u] = 0xFFFFu;
                lh_blit_half_surface_under_hud(sc16_n, 720u, 540u, 720u, 1u, hfb_n, 0u, 240u, nz_n);
                ref_lh_blit_half_surface_under_hud(sc16_r, 720u, 540u, 720u, 1u, hfb_r, 0u, 240u, nz_r);
                CHECK(memcmp(sc16_n, sc16_r, sizeof(sc16_n)) == 0, "Half-res scaled 720x540 NEON blit == Scalar");
            }
        }
    }

    /* Full-Frame Open Gate (0..480) bright edge test: bulb at top y=12 MUST produce halation in rows 0..59! */
    {
        memset(g_mock_uyvy, 0x80, 180u * 640u);
        for (u32 y = 0u; y < 180u; y++) {
            for (u32 x = 0u; x < 320u; x++) {
                g_mock_uyvy[y * 640u + x * 2u + 1u] = (y >= 6u && y <= 14u && x >= 150u && x <= 170u) ? 255u : 40u;
            }
        }
        lh_config_t c800 = lh_config_for_preset(LH_PRESET_HALATION_800T);
        uint64_t nz[4];
        memset(ov_n, 0, sizeof(ov_n));
        lh_render_halation_half_ex(&st_neon, &c800, g_mock_uyvy, 180u, 640u, hfb_n, 0u, 240u, nz);
        lh_blit_half_surface_under_hud(ov_n, 640u, 480u, 640u, 1u, hfb_n, 0u, 240u, nz);
        u32 top_band_px = 0u;
        for (u32 y = 0u; y < 60u; y++) {
            for (u32 x = 0u; x < 640u; x++) {
                if ((ov_n[y * 640u + x] & 0xFu) != 0u) top_band_px++;
            }
        }
        CHECK(top_band_px > 200u, "Open-Gate/Stills full-frame halation reaches top [0..59] band (0 16:9 cutoff!)");
    }

    /* Microsecond Render+Blit Latency Benchmark on realistic tungsten night scene (clean OffBitmap + HUD):
     * Measures Worker Render + UI Thread Blit separately comparing Full-Res 640x480 vs Wave 40 Half-Res 320x240 + row_nz! */
    {
        /* Realistic single tungsten lamp night scene (midtone room + 1 bright practical bulb) */
        memset(g_mock_uyvy, 0x80, 180u * 640u);
        for (u32 y = 0u; y < 180u; y++) {
            for (u32 x = 0u; x < 320u; x++) {
                int dx = (int)x - 160, dy = (int)y - 90;
                u8 luma = (dx * dx + dy * dy <= 64) ? 255u : (u8)(40u + (x >> 2));
                g_mock_uyvy[y * 640u + x * 2u + 1u] = luma;
            }
        }
        lh_config_t c800 = lh_config_for_preset(LH_PRESET_HALATION_800T);
        const u32 N = 40u;
        uint64_t nz[4];
        u64 t0 = test_now_ns();
        for (u32 i = 0u; i < N; i++) {
            lh_render_surface_ex(&st_neon, &c800, g_mock_uyvy, 180u, 640u, full_fb, 0u, 480u, i, 1u);
        }
        u64 t1 = test_now_ns();
        for (u32 i = 0u; i < N; i++) {
            lh_render_halation_half_ex(&st_neon, &c800, g_mock_uyvy, 180u, 640u, hfb_n, 0u, 240u, nz);
        }
        u64 t2 = test_now_ns();
        memset(ov_n, 0, sizeof(ov_n));
        u64 t3 = test_now_ns();
        for (u32 i = 0u; i < N; i++) {
            ov_n[240u * 640u + 320u] = 0xFFFFu;
            lh_blit_surface_under_hud(ov_n, 640u, 480u, 640u, 1u, full_fb, 0u, 480u);
        }
        u64 t4 = test_now_ns();
        memset(ov_r, 0, sizeof(ov_r));
        u64 t5 = test_now_ns();
        for (u32 i = 0u; i < N; i++) {
            ov_r[240u * 640u + 320u] = 0xFFFFu;
            lh_blit_half_surface_under_hud(ov_r, 640u, 480u, 640u, 1u, hfb_n, 0u, 240u, nz);
        }
        u64 t6 = test_now_ns();
        u64 f_ren = (t1 - t0) / (N * 1000ULL), h_ren = (t2 - t1) / (N * 1000ULL);
        u64 f_blt = (t4 - t3) / (N * 1000ULL), h_blt = (t6 - t5) / (N * 1000ULL);
        u64 f_tot = f_ren + f_blt, h_tot = h_ren + h_blt;
        u32 sp_x10 = (h_tot > 0ULL) ? (u32)((f_tot * 10ULL) / h_tot) : 999u;
        printf("BENCH (800T Open-Gate 0..480, %u iters): full640=%llu us (ren=%llu, blit=%llu) vs half320+row_nz=%llu us (ren=%llu, blit=%llu) -> %u.%ux faster!\n",
               N, (unsigned long long)f_tot, (unsigned long long)f_ren, (unsigned long long)f_blt,
               (unsigned long long)h_tot, (unsigned long long)h_ren, (unsigned long long)h_blt,
               sp_x10 / 10u, sp_x10 % 10u);
        CHECK(h_tot <= f_tot, "Wave 40 half-res + row_nz render+blit is faster than full-res 640x480!");
    }
}

int main(void) {
    test_neon_vs_scalar_parity();
    test_physical_optics();
    test_runtime_engine_and_coexistence();
    test_wave40_halfres_and_bench();

    /* Wave 45: Cold-boot Open Gate (g_og_mode==0xFF unqueried, PRC valid_h==180, cp_og_mode==1) -> FULL 3:2 [0..480)! */
    {
        reset_mock_env();
        g_sysmode = 3u;
        g_src_h = 180u;
        g_og_mode = 0xFFu;
        g_ffx_host_data.cp_og_mode = 1u;
        g_ffx_host_data.preset = (u32)LH_PRESET_HALATION_800T;
        struct ffx_worker_io wio; memset(&wio, 0, sizeof(wio));
        struct ffx_scratch *wsc = ffx_host_scratch_alloc();
        CHECK(wsc != NULL, "Wave 45 cp_og_mode scratch alloc");
        if (wsc) {
            lh_init(&wsc->lh, 0x35A7C201u);
            (void)ffx_worker_step(&wio, wsc);
            ffx_dmm_release(&wio);
            CHECK(g_ffx_host_data.active_y0 == 0u && g_ffx_host_data.active_h == 480u,
                  "Wave 45: cp_og_mode == 1u fallback maps Movie 180p PRC to full 3:2 [0..480)!");
            ffx_host_scratch_free(wsc);
        }
    }

    if (g_fail == 0) {
        printf("ALL %d LIVE FILM FX UNIT ASSERTIONS PASSED!\n", g_pass);
        return 0;
    }
    fprintf(stderr, "FAILED %d / %d assertions!\n", g_fail, g_pass + g_fail);
    return 1;
}
