/*
 * test_split_lut_v1.c — Exhaustive Host x86_64 & WSL2 QEMU AArch64 Cortex-A53 NEON Parity Unit Tests
 *                       for Wave 49E Live Split-Screen 50/50 LUT / Film Look Compare (`split_lut_c2_v1`)
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define HOST_TEST 1
#include "split_lut_core.h"

/* Scalar reference symbols from split_scalar_ref.c (compiled with -DSPLIT_FORCE_SCALAR=1) */
void ref_split_build_knot_tables(u8 knot_idx[256], u16 knot_frac[256], u32 is_slog3_domain);
void ref_split_unpack_ipsx_20x20x20(const u8 *ipsx_sram, u8 cube_rgb[SPLIT_CUBE_BYTES]);
void ref_split_build_fallback_cube(u8 cube_rgb[SPLIT_CUBE_BYTES], u32 is_slog3);
void ref_split_uyvy_row_to_rgb8(const u8 *uyvy, u32 width_px, u8 *rgb_out);
void ref_split_trilinear_lookup_px(const u8 cube_rgb[SPLIT_CUBE_BYTES],
                                   const u8 knot_idx[256], const u16 knot_frac[256],
                                   u8 r, u8 g, u8 b,
                                   u8 *out_r, u8 *out_g, u8 *out_b);
void ref_split_render_frame_rgba4444(
    const u8 *uyvy_buf, u32 src_h, u32 row_stride,
    const u8 cube_rgb[SPLIT_CUBE_BYTES],
    const u8 knot_idx[256], const u16 knot_frac[256],
    u8 *row_rgb_tmp,
    u32 mode, u32 wipe_pct, u32 hw_disp_lut_on,
    u32 active_y0_480, u32 active_y1_480,
    u32 fb_out[SPLIT_SURF_W * SPLIT_SURF_H]);
void ref_split_blit_surface_and_chrome_under_hud(
    void *dst_virt, u32 bmp_w, u32 bmp_h, u32 rowpx, u32 fmt,
    const u32 fb[SPLIT_SURF_W * SPLIT_SURF_H],
    u32 mode, u32 wipe_pct, u32 active_y0_480, u32 active_y1_480,
    const char *lut_tag);

/* Host mock state for split_lut_block.c */
struct split_lut_data g_host_split_data;

static u32  m_sm = 3u, m_sid = 0u, m_rec = 0u, m_log = 1u, m_disp_lut = MLUT_DISP_LUT_OFF;
static u32  m_scope = 0u, m_og = 0u, m_ff60 = 0u;
static u64  m_now_ms = 1000ULL;
static int  m_mltr_present = 0;
static u32  m_mltr_kind = SPLIT_LUT_SRC_MLTR_RAM;
static char m_mltr_tag[8] = "LUT1";
static u8   m_mltr_ipsx[SPLIT_IPSX_SRAM_BYTES];
static char m_last_toast[64];
static u32  m_toast_cnt = 0u;
static u32  m_last_toast_ms = 0u;
static int  m_seen_load_lut_toast = 0;
static int  m_pill_clears = 0;
static u32  m_touch_down = 0u;
static i32  m_touch_x = 0, m_touch_y = 0;
static int  m_scratch_allocs = 0, m_scratch_frees = 0;
static int  m_dmm_held = 0;
static u32  m_redraws = 0u;
static u32  m_prev_dirty_ret = 0u, m_prev_preswap_cnt = 0u;
static u32  m_partial_dirty = 0u, m_full_clear = 1u;
static u16  m_offbmp16[640u * 480u];
static u8   m_cp_adam[SPLIT_CP_PRC_ADAM_LEN];
static u8   m_uyvy_src[SPLIT_UYVY_MAX_ROWS * 640u];

u32  host_sysmode(void)        { return m_sm; }
u32  host_top_sid(void)        { return m_sid; }
u32  host_rec_status(void)     { return m_rec; }
u32  host_log_shoot(void)      { return m_log; }
u32  host_disp_lut(void)       { return m_disp_lut; }
u32  host_scope_mode(void)     { return m_scope; }
u32  host_og_mode(void)        { return m_og; }
u32  host_ff60_mode(void)      { return m_ff60; }
u64  host_monotonic_ms(void)   { return m_now_ms; }
void host_sleep_ms(u32 ms)     { m_now_ms += ms; }
u32  host_label_make(void)     { return 1u; }
void host_request_redraw(void) { m_redraws++; }
int  host_spawn_worker(void *(*fn)(void *)) { (void)fn; return 0; }
void *host_alloc_scratch(void) { m_scratch_allocs++; return calloc(1, sizeof(struct split_lut_scratch)); }
void  host_free_scratch(void *p) { if (p) { m_scratch_frees++; free(p); } }
int  host_probe_mltr_lut(const u8 **out_ipsx, u32 *out_kind, char out_tag[8]) {
    if (!m_mltr_present) return 0;
    *out_ipsx = m_mltr_ipsx;
    *out_kind = m_mltr_kind;
    memcpy(out_tag, m_mltr_tag, 8);
    return 1;
}
void host_emit_toast(u32 prio, u32 accent, u32 dur_ms, const char *msg) {
    (void)prio; (void)accent;
    m_toast_cnt++;
    m_last_toast_ms = dur_ms;
    snprintf(m_last_toast, sizeof(m_last_toast), "%s", msg ? msg : "");
    if (msg && strstr(msg, "LOAD MONITOR LUT FIRST") != NULL) m_seen_load_lut_toast = 1;
}
void host_clear_pill(void) { m_pill_clears++; }
int  host_read_panel_touch(u32 *out_down, i32 *out_x, i32 *out_y) {
    *out_down = m_touch_down;
    *out_x = m_touch_x;
    *out_y = m_touch_y;
    return 1;
}
int  host_ops_attach(volatile struct split_lut_data *d) { d->ops_hooked = 1u; return 1; }
void host_ops_detach(volatile struct split_lut_data *d) { d->ops_hooked = 0u; }
u32  host_prev_is_dirty(void) { return m_prev_dirty_ret; }
void host_prev_preswap(void) { m_prev_preswap_cnt++; }
u32  host_gfxeng_has_partial(void) { return m_partial_dirty; }
void host_gfxeng_prepare_full(u32 stock_dirty) { (void)stock_dirty; m_full_clear = 1u; }
u32  host_gfxeng_was_full_clear(void) { return m_full_clear; }
int  host_get_offbitmap(void **virt, u32 *w, u32 *h, u32 *rowpx, u32 *fmt) {
    *virt = m_offbmp16; *w = 640u; *h = 480u; *rowpx = 640u; *fmt = 1u;
    return 0;
}
int  host_dmm_open(u32 size) { (void)size; m_dmm_held = 1; return 0; }
void host_dmm_close(void) { m_dmm_held = 0; }
int  host_cp_read_ro(u32 cp_addr, u8 *dst, u32 len) {
    if (cp_addr == SPLIT_CP_PRC_ADAM_BASE && len <= sizeof(m_cp_adam)) {
        memcpy(dst, m_cp_adam, len);
        return 0;
    }
    if (cp_addr >= 0x80000000u && cp_addr - 0x80000000u + len <= sizeof(m_uyvy_src)) {
        memcpy(dst, m_uyvy_src + (cp_addr - 0x80000000u), len);
        return 0;
    }
    memset(dst, 0, len);
    return 0;
}
int host_devmem_read_ro(u64 phys, u8 *dst, u32 len) {
    (void)phys; memset(dst, 0, len); return 0;
}

#include "split_lut_block.c"

static unsigned g_pass = 0u, g_fail = 0u;
#define CHECK(cond) do { \
    if (cond) { g_pass++; } \
    else { g_fail++; fprintf(stderr, "FAIL line %d: %s\n", __LINE__, #cond); } \
} while (0)

static void pack_ipsx_vertex(u8 *ipsx, u32 ir, u32 ig, u32 ib, u16 qr, u16 qg, u16 qb) {
    u32 bank = ((ir & 1u) << 2u) | ((ig & 1u) << 1u) | (ib & 1u);
    u32 elem = (ir >> 1u) * 100u + (ig >> 1u) * 10u + (ib >> 1u);
    u32 off  = bank * 2000u + elem * 2u;
    ipsx[0u     + off] = (u8)(qr & 0xFFu); ipsx[0u     + off + 1u] = (u8)(qr >> 8u);
    ipsx[16000u + off] = (u8)(qg & 0xFFu); ipsx[16000u + off + 1u] = (u8)(qg >> 8u);
    ipsx[32000u + off] = (u8)(qb & 0xFFu); ipsx[32000u + off + 1u] = (u8)(qb >> 8u);
}

static void build_test_ipsx(u8 *ipsx) {
    memset(ipsx, 0, SPLIT_IPSX_SRAM_BYTES);
    for (u32 ir = 0u; ir < 20u; ir++) {
        for (u32 ig = 0u; ig < 20u; ig++) {
            for (u32 ib = 0u; ib < 20u; ib++) {
                /* Distinct non-identity cinema transform: warm tint + boosted contrast + cross-channel shift */
                u16 qr = (u16)((ir * 431u + ig * 20u) > 8192u ? 8192u : (ir * 431u + ig * 20u));
                u16 qg = (u16)((ig * 410u + ib * 15u) > 8192u ? 8192u : (ig * 410u + ib * 15u));
                u16 qb = (u16)((ib * 360u + ir * 10u) > 8192u ? 8192u : (ib * 360u + ir * 10u));
                pack_ipsx_vertex(ipsx, ir, ig, ib, qr, qg, qb);
            }
        }
    }
}

static void populate_mock_adam_and_uyvy(u32 frame_seq) {
    memset(m_cp_adam, 0, sizeof(m_cp_adam));
    u8 *base = m_cp_adam + SPLIT_CP_PRC_ADAM_OFF;
    /* widx = 1 -> latest slot = 0 */
    u32 widx = 1u, rcnt = 10u + frame_seq;
    memcpy(base + SPLIT_PRC_ADAM_WIDX_OFF,  &widx, 4);
    memcpy(base + SPLIT_PRC_ADAM_COUNT_OFF, &rcnt, 4);
    u8 *slot = base + SPLIT_PRC_ADAM_RING_OFF;
    u8 *lvl1 = slot + SPLIT_PRC_LEVEL_BYTES;
    u64 phys = 0x500000000ULL; /* CP DRAM 5G -> cp_addr = 0x80000000 */
    u16 cw = 320u, h = 180u, vw = 320u, vh = 180u;
    memcpy(lvl1 + 0x00u, &phys, 8);
    memcpy(lvl1 + 0x08u, &cw, 2);
    memcpy(lvl1 + 0x0au, &h,  2);
    memcpy(lvl1 + 0x0cu, &vw, 2);
    memcpy(lvl1 + 0x0eu, &vh, 2);
    memcpy(slot + 0x50u, &frame_seq, 4);
    memcpy(slot + 0x58u, &frame_seq, 4);

    /* Colorful horizontal/vertical gradient UYVY test pattern (320x180) */
    for (u32 y = 0u; y < 180u; y++) {
        u8 *row = m_uyvy_src + y * 640u;
        for (u32 x = 0u; x < 320u; x += 2u) {
            u8 y0 = (u8)(32u + ((x * 180u) / 320u));
            u8 y1 = (u8)(32u + (((x + 1u) * 180u) / 320u));
            u8 u  = (u8)(88u + ((y * 80u) / 180u));
            u8 v  = (u8)(168u - ((x * 80u) / 320u));
            row[x * 2u + 0u] = u;
            row[x * 2u + 1u] = y0;
            row[x * 2u + 2u] = v;
            row[x * 2u + 3u] = y1;
        }
    }
}

static void test_suite1_ipsx_and_trilinear_parity(void) {
    u8 ipsx[SPLIT_IPSX_SRAM_BYTES];
    u8 cube_n[SPLIT_CUBE_BYTES], cube_r[SPLIT_CUBE_BYTES];
    u8 ki_n[256], ki_r[256];
    u16 kf_n[256], kf_r[256];

    build_test_ipsx(ipsx);
    split_unpack_ipsx_20x20x20(ipsx, cube_n);
    ref_split_unpack_ipsx_20x20x20(ipsx, cube_r);
    CHECK(memcmp(cube_n, cube_r, SPLIT_CUBE_BYTES) == 0);

    split_build_knot_tables(ki_n, kf_n, 1u);
    ref_split_build_knot_tables(ki_r, kf_r, 1u);
    CHECK(memcmp(ki_n, ki_r, 256) == 0);
    CHECK(memcmp(kf_n, kf_r, sizeof(kf_n)) == 0);
    CHECK(ki_n[0] == 0u && kf_n[0] == 0u);
    CHECK(ki_n[255] == 18u && kf_n[255] == 256u);

    /* 100% 0-LSB bit-exact NEON vs Scalar parity across 2,744 (14^3) RGB probes */
    u32 mismatches = 0u;
    for (u32 r = 0u; r < 256u; r += 19u) {
        for (u32 g = 0u; g < 256u; g += 19u) {
            for (u32 b = 0u; b < 256u; b += 19u) {
                u8 nr = 0u, ng = 0u, nb = 0u, rr = 0u, rg = 0u, rb = 0u;
                split_trilinear_lookup_px(cube_n, ki_n, kf_n, (u8)r, (u8)g, (u8)b, &nr, &ng, &nb);
                ref_split_trilinear_lookup_px(cube_r, ki_r, kf_r, (u8)r, (u8)g, (u8)b, &rr, &rg, &rb);
                if (nr != rr || ng != rg || nb != rb) mismatches++;
            }
        }
    }
    CHECK(mismatches == 0u);

    /* Exact corner check: black (0,0,0) -> (0,0,0), white (255,255,255) -> max vertex */
    u8 r0 = 1u, g0 = 1u, b0 = 1u, r1 = 0u, g1 = 0u, b1 = 0u;
    split_trilinear_lookup_px(cube_n, ki_n, kf_n, 0u, 0u, 0u, &r0, &g0, &b0);
    CHECK(r0 == 0u && g0 == 0u && b0 == 0u);
    split_trilinear_lookup_px(cube_n, ki_n, kf_n, 255u, 255u, 255u, &r1, &g1, &b1);
    CHECK(r1 == 255u && g1 == 251u && b1 == 219u);

    /* Verify S-709 & Kodak 2383 fallback cubes are monotonic on neutral ramp & parity-identical */
    for (u32 is_log = 0u; is_log <= 1u; is_log++) {
        split_build_fallback_cube(cube_n, is_log);
        ref_split_build_fallback_cube(cube_r, is_log);
        CHECK(memcmp(cube_n, cube_r, SPLIT_CUBE_BYTES) == 0);
        split_build_knot_tables(ki_n, kf_n, is_log);
        u8 prev_g = 0u;
        int mono = 1;
        for (u32 v = 0u; v < 256u; v += 8u) {
            u8 or_ = 0u, og = 0u, ob = 0u;
            split_trilinear_lookup_px(cube_n, ki_n, kf_n, (u8)v, (u8)v, (u8)v, &or_, &og, &ob);
            if (og < prev_g) mono = 0;
            prev_g = og;
        }
        CHECK(mono == 1);
    }
}

static void test_suite2_uyvy_neon_parity(void) {
    u8 uyvy[SPLIT_SURF_W * 2u];
    u8 rgb_n[SPLIT_SURF_W * 3u], rgb_r[SPLIT_SURF_W * 3u];
    for (u32 i = 0u; i < SPLIT_SURF_W; i += 2u) {
        uyvy[i * 2u + 0u] = (u8)((i * 7u) & 0xFFu);        /* U across 0..255 */
        uyvy[i * 2u + 1u] = (u8)((i * 11u + 13u) & 0xFFu); /* Y0 across 0..255 */
        uyvy[i * 2u + 2u] = (u8)((255u - i * 5u) & 0xFFu); /* V across 0..255 */
        uyvy[i * 2u + 3u] = (u8)((i * 3u + 200u) & 0xFFu); /* Y1 across 0..255 */
    }
    split_uyvy_row_to_rgb8(uyvy, SPLIT_SURF_W, rgb_n);
    ref_split_uyvy_row_to_rgb8(uyvy, SPLIT_SURF_W, rgb_r);
    CHECK(memcmp(rgb_n, rgb_r, sizeof(rgb_n)) == 0);
}

static void test_suite3_modes_safezone_and_hud_preservation(void) {
    static u8 cube[SPLIT_CUBE_BYTES], row_tmp[SPLIT_SURF_W * 3u + 48u];
    static u8 ki[256];
    static u16 kf[256];
    static u32 fb_n[SPLIT_SURF_W * SPLIT_SURF_H], fb_r[SPLIT_SURF_W * SPLIT_SURF_H];
    static u16 ob_n[640u * 480u], ob_r[640u * 480u];
    static u32 ob32[640u * 480u];

    populate_mock_adam_and_uyvy(1u);
    build_test_ipsx(m_mltr_ipsx);
    split_unpack_ipsx_20x20x20(m_mltr_ipsx, cube);
    split_build_knot_tables(ki, kf, 1u);

    const u32 modes[7]  = { SPLIT_MODE_VERT_50, SPLIT_MODE_VERT_50, SPLIT_MODE_HORIZ_50, SPLIT_MODE_HORIZ_50, SPLIT_MODE_WIPE_SWEEP, SPLIT_MODE_WIPE_SWEEP, SPLIT_MODE_WIPE_SWEEP };
    const u32 wipes[7]  = { 50u, 20u, 50u, 75u, 25u, 50u, 75u };

    for (u32 tc = 0u; tc < 7u; tc++) {
        /* 1. Render half-res split surface: bit-exact NEON vs Scalar across full-bleed 3:2 Open Gate [0..479]! */
        split_render_frame_rgba4444(m_uyvy_src, 180u, 640u, cube, ki, kf, row_tmp,
                                    modes[tc], wipes[tc], 0u, 0u, 479u, fb_n);
        ref_split_render_frame_rgba4444(m_uyvy_src, 180u, 640u, cube, ki, kf, row_tmp,
                                        modes[tc], wipes[tc], 0u, 0u, 479u, fb_r);
        CHECK(memcmp(fb_n, fb_r, sizeof(fb_n)) == 0);

        /* Verify Original half is transparent (0x00000000) & LUT half is opaque 8-bit ABGR8888 across FULL 3:2 Open Gate [0..479]! */
        if (modes[tc] == SPLIT_MODE_VERT_50 || modes[tc] == SPLIT_MODE_WIPE_SWEEP) {
            u32 sx = (SPLIT_SURF_W * wipes[tc]) / 100u;
            CHECK(fb_n[5u * SPLIT_SURF_W + (sx - 10u)] == 0u);
            CHECK((fb_n[5u * SPLIT_SURF_W + (sx + 10u)] >> 24u) == 0xFFu);
            CHECK(fb_n[120u * SPLIT_SURF_W + (sx - 10u)] == 0u);
            CHECK((fb_n[120u * SPLIT_SURF_W + (sx + 10u)] >> 24u) == 0xFFu);
            CHECK((fb_n[235u * SPLIT_SURF_W + (sx + 10u)] >> 24u) == 0xFFu);
        } else {
            u32 hy_span = 239u;
            u32 shy = (hy_span * wipes[tc] + 50u) / 100u;
            CHECK(fb_n[(shy - 10u) * SPLIT_SURF_W + 160u] == 0u);
            CHECK((fb_n[(shy + 10u) * SPLIT_SURF_W + 160u] >> 24u) == 0xFFu);
        }

        /* 2. Seed OffBitmap with opaque Sony HUD glyphs + anti-aliased HUD edges + sentinel top/bottom bars */
        memset(ob_n, 0, sizeof(ob_n));
        for (u32 x = 0u; x < 640u; x++) {
            ob_n[10u  * 640u + x] = 0x123Fu; /* Opaque top Sony HUD row */
            ob_n[432u * 640u + x] = 0x456Fu; /* Opaque bottom Sony HUD row */
            ob_n[470u * 640u + x] = 0x789Fu; /* Opaque bottom Sony HUD row */
        }
        /* Opaque Sony AF box inside frame + AA HUD edge (alpha=0x7) */
        for (u32 x = 350u; x < 420u; x++) ob_n[240u * 640u + x] = 0x0F0Fu;
        ob_n[241u * 640u + 400u] = 0xFFF7u;
        memcpy(ob_r, ob_n, sizeof(ob_n));

        split_blit_surface_and_chrome_under_hud(ob_n, 640u, 480u, 640u, 1u, fb_n,
                                                modes[tc], wipes[tc], 0u, 479u, "LUT1");
        ref_split_blit_surface_and_chrome_under_hud(ob_r, 640u, 480u, 640u, 1u, fb_r,
                                                    modes[tc], wipes[tc], 0u, 479u, "LUT1");
        CHECK(memcmp(ob_n, ob_r, sizeof(ob_n)) == 0);

        /* HARD INVARIANT: Opaque Sony top/bottom HUD rows stay 100% unmodified UNDER full-bleed Open Gate! */
        int hud_bars_ok = 1;
        for (u32 x = 0u; x < 640u; x++) {
            if (ob_n[10u  * 640u + x] != 0x123Fu) hud_bars_ok = 0;
            if (ob_n[432u * 640u + x] != 0x456Fu) hud_bars_ok = 0;
            if (ob_n[470u * 640u + x] != 0x789Fu) hud_bars_ok = 0;
        }
        CHECK(hud_bars_ok == 1);

        /* Full-bleed 3:2 Open Gate grades transparent gaps at y=20 (top) & y=455 (bottom) on the LUT side! */
        if (modes[tc] == SPLIT_MODE_VERT_50 || modes[tc] == SPLIT_MODE_WIPE_SWEEP) {
            u32 sx = (640u * wipes[tc]) / 100u;
            CHECK(ob_n[20u * 640u + (sx - 20u)] == 0u);
            CHECK((ob_n[20u * 640u + (sx + 20u)] & 0x000Fu) == 0x000Fu);
            CHECK((ob_n[455u * 640u + (sx + 20u)] & 0x000Fu) == 0x000Fu);
        } else {
            CHECK(ob_n[20u * 640u + 320u] == 0u);
            CHECK((ob_n[455u * 640u + 320u] & 0x000Fu) == 0x000Fu);
        }

        /* HARD INVARIANT: Opaque Sony HUD pixels inside graded region stay 100% unmodified! */
        int hud_ok = 1;
        for (u32 x = 350u; x < 420u; x++) {
            if (ob_n[240u * 640u + x] != 0x0F0Fu) hud_ok = 0;
        }
        CHECK(hud_ok == 1);

        /* Verify crisp 2 px divider line exists at expected coordinates (incl. dragged Horiz!) */
        if (modes[tc] == SPLIT_MODE_HORIZ_50) {
            u32 sy = (479u * wipes[tc] + 50u) / 100u;
            CHECK(ob_n[sy * 640u + 100u] == 0xFA2Fu);
            CHECK(ob_n[(sy - 1u) * 640u + 100u] == 0xFA2Fu);
            /* Verify zero bulky top-bar corner pill box above y=65 in Horizontal 50%/75% */
            CHECK(ob_n[48u * 640u + 320u] == 0u);
        } else {
            u32 sx = (640u * wipes[tc]) / 100u;
            u16 exp_div = (modes[tc] == SPLIT_MODE_WIPE_SWEEP) ? 0x3BFFu : 0xFA2Fu;
            CHECK(ob_n[200u * 640u + sx] == exp_div);
            CHECK(ob_n[200u * 640u + (sx - 1u)] == exp_div);
        }
    }

    /* 3. Verify Display LUT ON inversion (Left = 8-bit PRC Original opaque, Right = 0 HW LUT pass-through) */
    split_render_frame_rgba4444(m_uyvy_src, 180u, 640u, cube, ki, kf, row_tmp,
                                SPLIT_MODE_VERT_50, 50u, 1u /* hw_disp_lut_on */, 42u, 431u, fb_n);
    CHECK((fb_n[120u * SPLIT_SURF_W + 80u]  >> 24u) == 0xFFu);
    CHECK(fb_n[120u * SPLIT_SURF_W + 240u] == 0u);

    /* 3B. Verify 4x4 Ordered Bayer Dithering: pure black/white 0 speckle + smooth dark mid-step tone! */
    memset(fb_n, 0, sizeof(fb_n));
    for (u32 hy = 40u; hy < 80u; hy++) {
        for (u32 hx = 10u; hx < 40u; hx++) fb_n[hy * SPLIT_SURF_W + hx] = 0xFF000000u; /* pure black */
        for (u32 hx = 40u; hx < 70u; hx++) fb_n[hy * SPLIT_SURF_W + hx] = 0xFFFFFFFFu; /* pure white */
        for (u32 hx = 70u; hx < 100u; hx++) fb_n[hy * SPLIT_SURF_W + hx] = 0xFF080808u; /* dark mid-step 8/255 */
    }
    memset(ob_n, 0, sizeof(ob_n));
    split_blit_surface_and_chrome_under_hud(ob_n, 640u, 480u, 640u, 1u, fb_n,
                                            SPLIT_MODE_VERT_50, 50u, 0u, 479u, "LUT");
    u32 blk_bad = 0u, wht_bad = 0u, dither_sum = 0u;
    for (u32 y = 100u; y < 104u; y++) {
        for (u32 x = 32u; x < 36u; x++) if (ob_n[y * 640u + x] != 0x000Fu) blk_bad++;
        for (u32 x = 96u; x < 100u; x++) if (ob_n[y * 640u + x] != 0xFFFFu) wht_bad++;
        for (u32 x = 160u; x < 164u; x++) dither_sum += (u32)((ob_n[y * 640u + x] >> 12u) & 0xFu);
    }
    CHECK(blk_bad == 0u);
    CHECK(wht_bad == 0u);
    CHECK(dither_sum >= 7u && dither_sum <= 8u); /* 8/17 * 16 = 7.53 -> 7 or 8 of 16 pixels lit! */

    /* 4. Verify ABGR8888 (fmt == 2) letterbox bounds [60..419] & HUD preservation */
    memset(ob32, 0, sizeof(ob32));
    ob32[200u * 640u + 400u] = 0xFF00FF00u;
    ob32[435u * 640u + 100u] = 0xFF112233u;
    split_render_frame_rgba4444(m_uyvy_src, 180u, 640u, cube, ki, kf, row_tmp,
                                SPLIT_MODE_VERT_50, 50u, 0u, 60u, 419u, fb_n);
    split_blit_surface_and_chrome_under_hud(ob32, 640u, 480u, 640u, 2u, fb_n,
                                            SPLIT_MODE_VERT_50, 50u, 60u, 419u, "LUT");
    CHECK(ob32[200u * 640u + 400u] == 0xFF00FF00u);
    CHECK(ob32[435u * 640u + 100u] == 0xFF112233u);
    CHECK((ob32[200u * 640u + 450u] >> 24u) == 0xFFu);
    CHECK(ob32[200u * 640u + 100u] == 0u);
    CHECK(ob32[440u * 640u + 450u] == 0u);

    /* 5. Verify split_compute_active_band returns full-bleed 0..479 in Movie 3:2 Open Gate & Stills! */
    u32 ay0 = 99u, ay1 = 99u;
    split_compute_active_band(3u, 180u, 1u /* 4K 3:2 OG */, 0u, &ay0, &ay1);
    CHECK(ay0 == 0u && ay1 == 479u);
    split_compute_active_band(3u, 180u, 2u /* 5.7K 3:2 OG */, 0u, &ay0, &ay1);
    CHECK(ay0 == 0u && ay1 == 479u);
    split_compute_active_band(3u, 180u, 3u /* 2.40:1 Scope */, 0u, &ay0, &ay1);
    CHECK(ay0 == 106u && ay1 == 373u);
    split_compute_active_band(3u, 180u, 0u /* 16:9 */, 0u, &ay0, &ay1);
    CHECK(ay0 == 60u && ay1 == 419u);
    split_compute_active_band(2u, 214u, 0u /* Stills 3:2 */, 0u, &ay0, &ay1);
    CHECK(ay0 == 0u && ay1 == 479u);
}

static void test_suite4_control_block_lifecycle(void) {
    memset(&g_host_split_data, 0, sizeof(g_host_split_data));
    m_sm = 3u; m_sid = 0u; m_rec = 0u; m_log = 1u; m_disp_lut = MLUT_DISP_LUT_OFF;
    m_scope = 0u; m_og = 0u; m_ff60 = 0u; m_now_ms = 5000ULL;
    m_mltr_present = 0; m_seen_load_lut_toast = 0; m_toast_cnt = 0u; m_last_toast_ms = 0u;
    m_pill_clears = 0; m_touch_down = 0u; m_touch_x = 0; m_touch_y = 0;
    m_scratch_allocs = 0; m_scratch_frees = 0;

    CHECK(split_avail() == 0u);
    CHECK(split_cond() == 1u);
    CHECK(split_get() == 0u);
    CHECK(g_host_split_data.mmap_live == 0u);
    CHECK(g_host_split_data.ops_hooked == 0u);

    /* Arm Vertical 50/50 with NO MLTR LUT loaded -> toast "LOAD MONITOR LUT FIRST" + S709 fallback */
    split_set(SPLIT_MODE_VERT_50);
    CHECK(split_get() == SPLIT_MODE_VERT_50);
    CHECK(split_commit(SPLIT_ALIASES[SPLIT_MODE_VERT_50]) == 1u);
    CHECK(g_host_split_data.mode == SPLIT_MODE_VERT_50);
    CHECK(g_host_split_data.ops_hooked == 1u);
    CHECK(m_pill_clears >= 1); /* No permanent bulky NATV corner pill! */
    CHECK(m_last_toast_ms == SPLIT_TOAST_MS); /* Crisp 2.5 s UXMB toast */

    struct split_lut_scratch *sc = alloc_scratch_anon(&g_host_split_data);
    CHECK(sc != NULL && g_host_split_data.mmap_live == 1u);
    g_host_split_data.scratch_ptr = (u64)(uintptr_t)sc;

    struct split_worker_io io;
    memset(&io, 0, sizeof(io));
    populate_mock_adam_and_uyvy(10u);

    CHECK(split_worker_step(&g_host_split_data, &io, sc) == 1);
    CHECK(m_seen_load_lut_toast == 1);
    CHECK(g_host_split_data.lut_src_kind == SPLIT_LUT_SRC_FALLBACK_S709);
    CHECK(g_host_split_data.frames_captured == 1u);
    CHECK(g_host_split_data.ready_seq == 1u);

    /* Invoke dynamic UI hooks is_dirty + preswap -> draws onto OffBitmap */
    memset(m_offbmp16, 0, sizeof(m_offbmp16));
    CHECK(split_hook_is_dirty() == 1u);
    split_hook_preswap();
    CHECK(g_host_split_data.frames_blitted == 1u);
    CHECK(g_host_split_data.was_drawn == 1u);
    CHECK(m_prev_preswap_cnt == 1u);
    CHECK(m_offbmp16[200u * 640u + 320u] == 0xFA2Fu); /* Gold center divider */
    CHECK(m_offbmp16[450u * 640u + 320u] == 0u);      /* 0 px on bottom bar y >= 432! */

    /* Now load live MLTR LUT -> switches automatically to SPLIT_LUT_SRC_MLTR_RAM! */
    build_test_ipsx(m_mltr_ipsx);
    m_mltr_present = 1;
    populate_mock_adam_and_uyvy(11u);
    CHECK(split_worker_step(&g_host_split_data, &io, sc) == 1);
    CHECK(g_host_split_data.lut_src_kind == SPLIT_LUT_SRC_MLTR_RAM);
    CHECK(strcmp(g_host_split_data.lut_short_tag, "LUT1") == 0);

    /* Enable Sony HW Display LUT -> switches to HW_DISP_ON (zero double-LUT!) */
    m_disp_lut = MLUT_DISP_LUT_ON;
    populate_mock_adam_and_uyvy(12u);
    CHECK(split_worker_step(&g_host_split_data, &io, sc) == 1);
    CHECK(g_host_split_data.hw_disp_lut_on == 1u);
    CHECK(g_host_split_data.lut_src_kind == SPLIT_LUT_SRC_HW_DISP_ON);
    m_disp_lut = MLUT_DISP_LUT_OFF;

    /* Touch-Drag Wipe Bar tests (0 exclusive grab -> single-tap Touch AF & out-of-band ignored!) */
    {
        /* Vari-angle flip transform parity check (Ver. 2.01 0x01797438) */
        i32 tx = 0, ty = 0;
        split_transform_panel_xy(100, 200, 0u, 0u, &tx, &ty); CHECK(tx == 100 && ty == 200);
        split_transform_panel_xy(100, 200, 1u, 0u, &tx, &ty); CHECK(tx == 279 && ty == 100);
        split_transform_panel_xy(100, 200, 1u, 1u, &tx, &ty); CHECK(tx == 200 && ty == 539);
        split_transform_panel_xy(100, 200, 2u, 0u, &tx, &ty); CHECK(tx == 200 && ty == 539);
        split_transform_panel_xy(100, 200, 2u, 1u, &tx, &ty); CHECK(tx == 279 && ty == 100);

        /* Gating: touch polling strictly disabled during active REC (rst 1/2), Playback, and Menu;
         * Movie Standby rec_status_procam 3 & 4 MUST remain enabled! */
        CHECK(split_should_poll_touch(3u, 0u, SPLIT_MODE_VERT_50, 0u) == 1u);
        CHECK(split_should_poll_touch(3u, 0u, SPLIT_MODE_VERT_50, 3u) == 1u); /* Movie Standby! */
        CHECK(split_should_poll_touch(3u, 0u, SPLIT_MODE_VERT_50, 4u) == 1u); /* Movie Standby! */
        CHECK(split_should_poll_touch(3u, 0u, SPLIT_MODE_VERT_50, 1u) == 0u); /* REC Start! */
        CHECK(split_should_poll_touch(3u, 0u, SPLIT_MODE_VERT_50, 2u) == 0u); /* Active REC! */
        CHECK(split_should_poll_touch(1u, 0u, SPLIT_MODE_VERT_50, 0u) == 0u); /* Playback! */
        CHECK(split_should_poll_touch(3u, 0x2e1u, SPLIT_MODE_VERT_50, 0u) == 0u); /* Menu! */

        /* 1. Single tap in middle band (dx=0) does NOT move divider (preserves Touch AF!) */
        m_touch_down = 1u; m_touch_x = 128; m_touch_y = 200;
        CHECK(split_worker_step(&g_host_split_data, &io, sc) == 1);
        CHECK(g_host_split_data.custom_wipe_pct == 0u);
        m_touch_down = 0u;
        CHECK(split_worker_step(&g_host_split_data, &io, sc) == 1);
        CHECK(g_host_split_data.custom_wipe_pct == 0u);

        /* 2. Drag outside middle band (y=40 top bar / y=420 bottom band) is strictly ignored! */
        m_touch_down = 1u; m_touch_x = 100; m_touch_y = 40;
        CHECK(split_worker_step(&g_host_split_data, &io, sc) == 1);
        m_touch_x = 500; m_touch_y = 200;
        CHECK(split_worker_step(&g_host_split_data, &io, sc) == 1);
        CHECK(g_host_split_data.custom_wipe_pct == 0u);
        m_touch_down = 0u;
        CHECK(split_worker_step(&g_host_split_data, &io, sc) == 1);

        /* 3. Horizontal drag in middle band y=200 slides vertical divider smoothly (10%..90%)! */
        m_touch_down = 1u; m_touch_x = 320; m_touch_y = 200;
        CHECK(split_worker_step(&g_host_split_data, &io, sc) == 1);
        m_touch_x = 480; m_touch_y = 205; /* +160 px -> 75% */
        CHECK(split_worker_step(&g_host_split_data, &io, sc) == 1);
        CHECK(g_host_split_data.custom_wipe_pct == 75u);
        CHECK(g_host_split_data.touch_drag_events >= 1u);
        m_touch_x = 10; m_touch_y = 205; /* clamped to 10% */
        CHECK(split_worker_step(&g_host_split_data, &io, sc) == 1);
        CHECK(g_host_split_data.custom_wipe_pct == 10u);
        m_touch_x = 630; m_touch_y = 205; /* clamped to 90% */
        CHECK(split_worker_step(&g_host_split_data, &io, sc) == 1);
        CHECK(g_host_split_data.custom_wipe_pct == 90u);
        m_touch_down = 0u;
        CHECK(split_worker_step(&g_host_split_data, &io, sc) == 1);

        /* 4. Vertical drag in Horizontal mode slides horizontal split smoothly (10%..90%)! */
        CHECK(split_commit(SPLIT_ALIASES[SPLIT_MODE_HORIZ_50]) == 1u);
        CHECK(g_host_split_data.custom_wipe_pct == 0u);
        m_touch_down = 1u; m_touch_x = 320; m_touch_y = 236;
        CHECK(split_worker_step(&g_host_split_data, &io, sc) == 1);
        m_touch_x = 322; m_touch_y = 334; /* +98 px down -> ~75% */
        CHECK(split_worker_step(&g_host_split_data, &io, sc) == 1);
        CHECK(g_host_split_data.custom_wipe_pct >= 74u && g_host_split_data.custom_wipe_pct <= 76u);
        m_touch_down = 0u;
        CHECK(split_worker_step(&g_host_split_data, &io, sc) == 1);

        /* 5. Active REC (rst == 2) suppresses touch drag completely! */
        u32 before_pct = g_host_split_data.custom_wipe_pct;
        m_rec = 2u;
        m_touch_down = 1u; m_touch_x = 320; m_touch_y = 200;
        CHECK(split_worker_step(&g_host_split_data, &io, sc) == 1);
        m_touch_y = 100;
        CHECK(split_worker_step(&g_host_split_data, &io, sc) == 1);
        CHECK(g_host_split_data.custom_wipe_pct == before_pct);
        m_rec = 0u; m_touch_down = 0u;
    }

    /* Wipe Sweep 25% -> 50% -> 75% on re-commit AND auto-step after 3000 ms */
    CHECK(split_commit(SPLIT_ALIASES[SPLIT_MODE_WIPE_SWEEP]) == 1u);
    CHECK(g_host_split_data.wipe_step == SPLIT_WIPE_STEP_25);
    CHECK(g_host_split_data.custom_wipe_pct == 0u);
    CHECK(m_last_toast_ms == SPLIT_TOAST_MS);
    CHECK(split_commit(SPLIT_ALIASES[SPLIT_MODE_WIPE_SWEEP]) == 1u);
    CHECK(g_host_split_data.wipe_step == SPLIT_WIPE_STEP_50);
    m_now_ms += SPLIT_WIPE_AUTO_MS + 10u;
    populate_mock_adam_and_uyvy(13u);
    CHECK(split_worker_step(&g_host_split_data, &io, sc) == 1);
    CHECK(g_host_split_data.wipe_step == SPLIT_WIPE_STEP_75);

    /* 0 ms Playback & Menu preemption! */
    m_sm = 1u; /* Playback */
    CHECK(split_worker_step(&g_host_split_data, &io, sc) == 1);
    CHECK(g_host_split_data.ready_seq == 0u);
    memset(m_offbmp16, 0, sizeof(m_offbmp16));
    split_hook_preswap();
    CHECK(m_offbmp16[200u * 640u + 320u] == 0u);

    m_sm = 3u; m_sid = 0x2e1u; /* Main Menu open */
    CHECK(split_worker_step(&g_host_split_data, &io, sc) == 1);
    CHECK(g_host_split_data.ready_seq == 0u);

    /* Full-field scope_osd mutual exclusion */
    m_sid = 0u; m_scope = 4u; /* False Color */
    CHECK(split_worker_step(&g_host_split_data, &io, sc) == 1);
    CHECK(g_host_split_data.scope_yields >= 1u);
    m_scope = 0u;

    /* Clean Off + Put-Back teardown -> mmap_live == 0 & ops_hooked == 0 & pill cleared! */
    split_dmm_release(&io);
    CHECK(m_dmm_held == 0);
    CHECK(split_commit(SPLIT_ALIASES[SPLIT_MODE_OFF]) == 1u);
    CHECK(split_worker_step(&g_host_split_data, &io, sc) == 0);
    free_scratch_anon(&g_host_split_data, sc);
    g_host_split_data.scratch_ptr = 0ULL;
    g_host_split_data.worker_state = SPLIT_WORKER_STOPPED;
    split_lut_putback();
    CHECK(g_host_split_data.mmap_live == 0u);
    CHECK(g_host_split_data.ops_hooked == 0u);
    CHECK(g_host_split_data.custom_wipe_pct == 0u);
    CHECK(m_scratch_allocs == m_scratch_frees);
}

int main(void) {
    test_suite1_ipsx_and_trilinear_parity();
    test_suite2_uyvy_neon_parity();
    test_suite3_modes_safezone_and_hud_preservation();
    test_suite4_control_block_lifecycle();

#if defined(__aarch64__) && defined(__ARM_NEON)
    const char *tgt = "AArch64-NEON-SIMD";
#else
    const char *tgt = "Host-Scalar";
#endif
    if (g_fail != 0u) {
        printf("TARGET=%s FAILED %u/%u ASSERTIONS\n", tgt, g_fail, g_pass + g_fail);
        return 1;
    }
    printf("TARGET=%s ALL %u SPLIT_LUT UNIT ASSERTIONS PASSED\n", tgt, g_pass);
    return 0;
}
