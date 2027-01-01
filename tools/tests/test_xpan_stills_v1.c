/*
 * test_xpan_stills_v1.c — Host Unit Test & Thumb-2 Cave Emulator for Wave 10 Track 4:
 *                         xpan_cp_c2_v1 (L16/17) + xpan_stills_c2_v1 (L36/37/38)
 *
 * Compiled with: zig cc -O2 -Wall -Wextra -Werror -DHOST_TEST test_xpan_stills_v1.c
 * Runs directly against real unpacked ILCE-7CM2 Ver. 2.01 cpapp-b.bin & appFw.so.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "frame_guides_core.h"
#include "xpan_stills_block.c"

/* Link directly against real frame_guides_block.c compiled as a second TU! */
struct fg_data_mirror {
    fg_u32 staged, gets, commits, last, label, label_id;
    fg_u32 matte_mode, change_seq, last_change_kind, matte_staged;
    fg_u32 matte_commits, render_calls;
    fg_u32 last_vp_xy, last_vp_wh, last_pg_xy, last_pg_wh;
    fg_u32 matte_inited, wakeup_calls;
    fg_u32 grid_mode, grid_staged, grid_commits, grid_gets;
    fg_u64 rec[2u * 32u];
};
struct fg_data_mirror g_fg_host_data;
extern fg_u32 fg_render_offbitmap(
    void *dst_virt, fg_u32 bmp_w, fg_u32 bmp_h, fg_u32 rowpx, fg_u32 fmt,
    fg_u32 sm, fg_u32 disp_num, fg_u32 disp_den,
    fg_u32 og_mode, fg_u32 dsq_idx, fg_u32 xpan_mode, fg_u32 fc_active);
extern void   fg_set(fg_u32 raw);
extern fg_u32 fg_commit(fg_u32 alias);
extern fg_u32 fg_matte_commit(fg_u32 alias);
extern void   fg_grid_set(fg_u32 raw);
extern fg_u32 fg_grid_commit(fg_u32 alias);

struct data g_host_data;

/* Deterministic mock CP RAM window & OS/HAL counters */
#define MOCK_CP_BYTES 0x01000000u /* covers 0x00108000..0x01107fff */
static u8  *g_cp_img      = NULL;
static u8  *g_cp_baseline = NULL;
static u8  *g_appfw_img   = NULL;

static u32  g_sysmode         = 2u;     /* 2=Stills, 3=Movie, 4=Playback */
static u32  g_active_sid      = 0u;     /* 0=scr0132_0001 Rear LCD LiveView */
static u32  g_dma_reads       = 0u;
static u32  g_dma_writes      = 0u;
static u32  g_ccache_calls    = 0u;
static u32  g_dmm_alloc_calls = 0u;
static u32  g_dmm_free_calls  = 0u;
static int  g_dmm_held        = 0;
static u32  g_sleep_calls     = 0u;
static u32  g_devmem_opens    = 0u;
static u32  g_redraw_wakeups   = 0u;
static u32  g_gperm_calls      = 0u;
static u32  g_full_dirty_calls = 0u;
static u32  g_stock_draw_calls = 0u;
static u64  g_clock_ms         = 10000ULL;
static u32  g_cl_val           = 0u;     /* ST */
static u32  g_cl_inh           = 0u;     /* 0 = Creative Look active */

struct mock_peer {
    int present;
    u32 ok, fail, err, last, alias, extra;
};
static struct mock_peer g_peers[4];

static int g_fg_present = 0;
static u32 g_scope_fc_active = 0u;
struct mock_w15_mb {
    int present;
    u32 seq, accent, dur_ms;
    char text[36];
};
static struct mock_w15_mb g_w15_mb[3]; /* 0=FCRK, 1=MLTR, 2=FILM v2 */
struct mock_fcrk_hud {
    int active;
    u32 accent, prog_pct, seq;
    char text[36];
};
static struct mock_fcrk_hud g_fcrk_hud;

/* Fault-injection triggers */
static u32  g_fail_dmm_count    = 0u;
static int  g_fail_devmem       = 0;
static u32  g_fail_dma_wr_nth   = 0u; /* 1-based write call index to fail */
static u32  g_fail_ccache_nth   = 0u; /* 1-based ccache call index to fail */
static u32  g_dma_wr_seq        = 0u;
static u32  g_ccache_seq        = 0u;
static u32  g_reentrant_xpan    = 0u; /* Wave 14 pending_alias coalescing test trigger */

/* Mock double-buffered OffBitmap (supports RGBA4444 fmt=1 and ABGR8888 fmt=2) */
#define MAX_FB_W 1024u
#define MAX_FB_H 768u
static u16  g_fb16[2][MAX_FB_W * MAX_FB_H];
static u32  g_fb32[2][MAX_FB_W * MAX_FB_H];
static u32  g_fb_idx   = 0u;
static u32  g_fb_w     = 640u;
static u32  g_fb_h     = 480u;
static u32  g_fb_rowpx = 640u;
static u32  g_fb_fmt   = 1u;
static int  g_fb_valid = 1;
static int  g_partial_dirty_only = 0;

static u32 g_asserts_passed = 0u;

#define CHECK(cond, msg) do { \
    if (!(cond)) { \
        fprintf(stderr, "ASSERT FAILED (%s:%d): %s\n", __FILE__, __LINE__, (msg)); \
        exit(1); \
    } \
    g_asserts_passed++; \
} while (0)

/* =========================================================================
 * Host Mock Implementations Required by xpan_stills_block.c
 * ========================================================================= */

u32 host_sysmode(void)          { return g_sysmode; }
u32 host_active_screen_id(void) { return g_active_sid; }
void host_request_redraw(void)  { g_redraw_wakeups++; }
void host_sleep_retry(void)     { g_sleep_calls++; }
int host_label_make(void)       { g_host_data.label_id = 0x01000042u; return 1; }
void host_gperm_finish(void)         { g_gperm_calls++; }
void host_force_full_dirty(void *ge) { (void)ge; g_full_dirty_calls++; }
u64  host_monotonic_ms(void)         { return g_clock_ms; }

u32 host_creative_look(u32 *out_inhibited) {
    if (out_inhibited) *out_inhibited = g_cl_inh;
    return g_cl_val;
}

int host_peer_state(u32 peer_id, u32 *out_ok, u32 *out_fail, u32 *out_err,
                    u32 *out_last, u32 *out_alias, u32 *out_extra)
{
    if (peer_id >= 4u || !g_peers[peer_id].present) return 0;
    *out_ok    = g_peers[peer_id].ok;
    *out_fail  = g_peers[peer_id].fail;
    *out_err   = g_peers[peer_id].err;
    *out_last  = g_peers[peer_id].last;
    *out_alias = g_peers[peer_id].alias;
    *out_extra = g_peers[peer_id].extra;
    return 1;
}

fg_u32 host_fg_sysmode(void)        { return g_sysmode; }
fg_u32 host_fg_label_make(void)     { return 1u; }
void   host_fg_request_redraw(void) { g_redraw_wakeups++; }

int host_fg_probe(u32 *out_guide_mode, u32 *out_matte_mode, u32 *out_grid_mode,
                  u32 *out_change_seq, u32 *out_change_kind, fg_render_fn_t *out_fn)
{
    if (!g_fg_present) {
        *out_guide_mode = 0u; *out_matte_mode = 2u; *out_grid_mode = 0u;
        *out_change_seq = 0u; *out_change_kind = 0u; *out_fn = NULL;
        return 0;
    }
    *out_guide_mode  = g_fg_host_data.last;
    *out_matte_mode  = g_fg_host_data.matte_inited ? g_fg_host_data.matte_mode : 2u;
    *out_grid_mode   = g_fg_host_data.grid_mode;
    *out_change_seq  = g_fg_host_data.change_seq;
    *out_change_kind = g_fg_host_data.last_change_kind;
    *out_fn          = fg_render_offbitmap;
    return 1;
}

u32 host_scope_fc_active(u32 sm) {
    return (sm == 3u) ? g_scope_fc_active : 0u;
}

static u32 g_scope_mock_mode = 0u;
static u32 g_scope_mock_commits = 0u;
static int g_scope_mock_present = 0;
static u32 g_ff60p_mock_mode = 0u;
static u32 g_mlut_mock_mode  = 0u;
static u32 g_ps_mock_mode    = 0u;
static u32 g_wh_mock_pending = 0u;
static int g_sfx_ghost_ready = 0;
static u32 g_sfx_ghost_seq = 0u;
static u8  g_sfx_ghost_y[64u * 48u];
static struct xpan_cinema_telem g_mock_telem;
static u32 g_mock_proxy_rec_on = 0u;
static u32 g_mock_proxy_autogate = 0u;
static u32 g_mock_movie_120p   = 0u;
static int g_mock_hyp_en       = 0;
static struct w24_hyp_peer g_mock_hyp_peer;
static int g_mock_ettr_en      = 0;
static struct w24_ettr_peer g_mock_ettr_peer;
static int g_mock_slate_armed  = 0;
static u32 g_mock_slate_paints = 0u;
static int g_mock_astro_armed  = 0;
static u32 g_mock_astro_paints = 0u;
static int g_mock_ffx_armed    = 0;
static u32 g_mock_ffx_paints   = 0u;
static int g_mock_ghost_armed  = 0;
static u32 g_mock_ghost_paints = 0u;
static u32 g_mock_rec_active   = 0u;
static int g_mock_audio_armed  = 0;
static u32 g_mock_audio_paints = 0u;
static int g_mock_vitals_armed = 0;
static u32 g_mock_vitals_paints = 0u;
static int g_mock_fiz_armed    = 0;
static u32 g_mock_fiz_paints   = 0u;
static int g_mock_uhdr_pb      = 0;
static int g_mock_uhdr_shoot   = 0;
static u32 g_mock_uhdr_paints  = 0u;
static int g_mock_ibis_armed   = 0;
static u32 g_mock_ibis_paints  = 0u;
static int g_mock_uxer_pb      = 0;
static int g_mock_uxer_shoot     = 0;
static int g_mock_uxer_natv_card = 0;
static u32 g_mock_uxer_paints    = 0u;
static int g_mock_arcade_armed = 0;
static u32 g_mock_arcade_paints = 0u;

static unsigned int mock_slate_render_cb(void *dst_virt, unsigned int bmp_w, unsigned int bmp_h,
                                         unsigned int rowpx, unsigned int fmt, unsigned int sm) {
    (void)sm;
    if (!dst_virt) return g_mock_slate_armed ? 1u : 0u;
    if (!g_mock_slate_armed || bmp_w < 320u || bmp_h < 240u || rowpx < bmp_w) return 0u;
    if (fmt == 1u) ((u16 *)dst_virt)[100u * rowpx + 100u] = 0xFFFFu;
    else           ((u32 *)dst_virt)[100u * rowpx + 100u] = 0xFFFFFFFFu;
    g_mock_slate_paints++;
    g_mock_slate_armed = 0; /* 1-frame optical flash! */
    return 1u;
}

static unsigned int mock_astro_render_cb(void *dst_virt, unsigned int bmp_w, unsigned int bmp_h,
                                         unsigned int rowpx, unsigned int fmt, unsigned int sm) {
    (void)sm;
    if (!dst_virt) return g_mock_astro_armed ? 1u : 0u;
    if (!g_mock_astro_armed || bmp_w < 320u || bmp_h < 240u || rowpx < bmp_w) return 0u;
    /* 650 nm pure red marker pixel for Star HFR / Bulb Stack HUD */
    if (fmt == 1u) ((u16 *)dst_virt)[200u * rowpx + 200u] = 0xF00Fu;
    else           ((u32 *)dst_virt)[200u * rowpx + 200u] = 0xFF0000FFu;
    g_mock_astro_paints++;
    return 1u;
}

static u16 mock_ffx_under_rgba4444(u16 dst_hud, u16 src_fx) {
    u32 sa = (u32)(src_fx & 0xFu);
    if (sa == 0u) return dst_hud;
    u32 da = (u32)(dst_hud & 0xFu);
    if (da == 0u) return src_fx;
    if (da == 0xFu) return dst_hud;
    u32 inv_da = 15u - da;
    u32 denom = da * 15u + sa * inv_da;
    u32 out_a = (denom + 7u) / 15u; if (out_a > 15u) out_a = 15u;
    u32 dr = (dst_hud >> 12) & 0xFu, dg = (dst_hud >> 8) & 0xFu, db = (dst_hud >> 4) & 0xFu;
    u32 sr = (src_fx  >> 12) & 0xFu, sg = (src_fx  >> 8) & 0xFu, sb = (src_fx  >> 4) & 0xFu;
    u32 half = denom >> 1;
    u32 r = (dr * da * 15u + sr * sa * inv_da + half) / denom;
    u32 g = (dg * da * 15u + sg * sa * inv_da + half) / denom;
    u32 b = (db * da * 15u + sb * sa * inv_da + half) / denom;
    return (u16)((r << 12) | (g << 8) | (b << 4) | out_a);
}

static unsigned int mock_ffx_render_cb(void *dst_virt, unsigned int bmp_w, unsigned int bmp_h,
                                       unsigned int rowpx, unsigned int fmt, unsigned int sm) {
    (void)sm;
    /* Mirror film_fx_live's automatic mutual exclusion vs scope_osd full-field modes {4,5,9,10} */
    if (g_scope_mock_present &&
        (g_scope_mock_mode == 4u || g_scope_mock_mode == 5u || g_scope_mock_mode == 9u || g_scope_mock_mode == 10u)) {
        return 0u;
    }
    if (!dst_virt) return g_mock_ffx_armed ? 1u : 0u;
    if (!g_mock_ffx_armed || bmp_w < 320u || bmp_h < 240u || rowpx < bmp_w) return 0u;
    if (fmt == 1u) {
        /* Composite 800T red-orange halation (0xF30A) strictly UNDER existing pixels across key test coordinates */
        u16 *fb = (u16 *)dst_virt;
        const u32 pts[6][2] = {
            { 320u, 240u }, /* open viewport */
            {  50u,  16u }, /* opaque Sony HUD (0xFFFF) */
            {  10u,  10u }, /* XPAN 65:24 opaque black bar (0x000F) */
            { 244u, 200u }, /* Frame Guides Golden Section hairline (0xFEBC) */
            { 200u, 200u }, /* Astro 650nm HUD (0xF00F) */
            { 320u, 425u }, /* Focus Rack Zone C HUD */
        };
        for (u32 i = 0u; i < 6u; i++) {
            u32 x = pts[i][0], y = pts[i][1];
            if (x < bmp_w && y < bmp_h) {
                fb[y * rowpx + x] = mock_ffx_under_rgba4444(fb[y * rowpx + x], 0xF30Au);
            }
        }
    }
    g_mock_ffx_paints++;
    return 1u;
}

static unsigned int mock_ghost_render_cb(void *dst_virt, unsigned int bmp_w, unsigned int bmp_h,
                                         unsigned int rowpx, unsigned int fmt, unsigned int sm) {
    (void)sm;
    if (g_scope_mock_present &&
        (g_scope_mock_mode == 4u || g_scope_mock_mode == 5u || g_scope_mock_mode == 9u || g_scope_mock_mode == 10u)) {
        return 0u;
    }
    if (!dst_virt) return g_mock_ghost_armed ? 1u : 0u;
    if (!g_mock_ghost_armed || bmp_w < 320u || bmp_h < 240u || rowpx < bmp_w) return 0u;
    if (fmt == 1u) {
        u16 *fb = (u16 *)dst_virt;
        /* Composite cyan-teal onion-skin / edge-diff (0x0CF8) strictly UNDER existing pixels, plus opaque Spot IRE pixel at (320, 260) */
        const u32 pts[4][2] = {
            { 320u, 220u }, /* open viewport */
            {  50u,  16u }, /* opaque Sony HUD (0xFFFF) */
            {  10u,  10u }, /* XPAN 65:24 opaque black bar (0x000F) */
            { 200u, 200u }, /* Astro 650nm HUD (0xF00F) */
        };
        for (u32 i = 0u; i < 4u; i++) {
            u32 x = pts[i][0], y = pts[i][1];
            if (x < bmp_w && y < bmp_h) {
                fb[y * rowpx + x] = mock_ffx_under_rgba4444(fb[y * rowpx + x], 0x0CF8u);
            }
        }
        fb[260u * rowpx + 320u] = 0x3DFCu; /* Spot IRE cyan badge pixel */
    }
    g_mock_ghost_paints++;
    return 1u;
}

static unsigned int mock_audio_render_cb(void *dst_virt, unsigned int bmp_w, unsigned int bmp_h,
                                         unsigned int rowpx, unsigned int fmt, unsigned int sm) {
    (void)sm;
    if (!dst_virt) return g_mock_audio_armed ? 1u : 0u;
    if (!g_mock_audio_armed || bmp_w < 320u || bmp_h < 240u || rowpx < bmp_w) return 0u;
    if (fmt == 1u) ((u16 *)dst_virt)[400u * rowpx + 80u] = 0x1CFDu; /* Pro Audio VU teal pixel */
    else           ((u32 *)dst_virt)[400u * rowpx + 80u] = 0xDD90C810u;
    g_mock_audio_paints++;
    return 1u;
}

static unsigned int mock_vitals_render_cb(void *dst_virt, unsigned int bmp_w, unsigned int bmp_h,
                                          unsigned int rowpx, unsigned int fmt, unsigned int sm) {
    (void)sm;
    if (!dst_virt) return g_mock_vitals_armed ? 1u : 0u;
    if (!g_mock_vitals_armed || bmp_w < 320u || bmp_h < 240u || rowpx < bmp_w) return 0u;
    if (fmt == 1u) ((u16 *)dst_virt)[64u * rowpx + 560u] = 0x3BFDu; /* Cinema Vitals cyan pill pixel */
    else           ((u32 *)dst_virt)[64u * rowpx + 560u] = 0xDDF8BD38u;
    g_mock_vitals_paints++;
    return 1u;
}

static unsigned int mock_fiz_render_cb(void *dst_virt, unsigned int bmp_w, unsigned int bmp_h,
                                       unsigned int rowpx, unsigned int fmt, unsigned int sm) {
    (void)sm;
    if (!dst_virt) return g_mock_fiz_armed ? 1u : 0u;
    if (!g_mock_fiz_armed || bmp_w < 320u || bmp_h < 240u || rowpx < bmp_w) return 0u;
    if (fmt == 1u) ((u16 *)dst_virt)[396u * rowpx + 320u] = 0xFA2Eu; /* Cine FIZ gold cue marker pixel */
    else           ((u32 *)dst_virt)[396u * rowpx + 320u] = 0xEE23A6F5u;
    g_mock_fiz_paints++;
    return 1u;
}

static unsigned int mock_uhdr_render_cb(void *dst_virt, unsigned int bmp_w, unsigned int bmp_h,
                                        unsigned int rowpx, unsigned int fmt, unsigned int sm) {
    int want = (sm == 4u && g_mock_uhdr_pb) || (sm == 2u && g_mock_uhdr_shoot);
    if (!dst_virt) return want ? 1u : 0u;
    if (!want || bmp_w < 320u || bmp_h < 240u || rowpx < bmp_w) return 0u;
    if (fmt == 1u) ((u16 *)dst_virt)[60u * rowpx + 540u] = 0xFD4Fu; /* UHDR gold badge pixel */
    else           ((u32 *)dst_virt)[60u * rowpx + 540u] = 0xFF44DDFFu;
    g_mock_uhdr_paints++;
    return 1u;
}

static unsigned int mock_ibis_render_cb(void *dst_virt, unsigned int bmp_w, unsigned int bmp_h,
                                        unsigned int rowpx, unsigned int fmt, unsigned int sm) {
    if (sm != 2u && sm != 3u) return 0u;
    if (!dst_virt) return g_mock_ibis_armed ? 1u : 0u;
    if (!g_mock_ibis_armed || bmp_w < 320u || bmp_h < 240u || rowpx < bmp_w) return 0u;
    if (fmt == 1u) ((u16 *)dst_virt)[120u * rowpx + 560u] = 0x2E7Fu; /* IBIS emerald stability pixel */
    else           ((u32 *)dst_virt)[120u * rowpx + 560u] = 0xFF77EE22u;
    g_mock_ibis_paints++;
    return 1u;
}

static unsigned int mock_uxer_render_cb(void *dst_virt, unsigned int bmp_w, unsigned int bmp_h,
                                        unsigned int rowpx, unsigned int fmt, unsigned int sm) {
    int clean_ui = (g_host_data.swipe_clean_mute != 0u || g_host_data.hud_mode == XPAN_HUD_OFF);
    int want_shoot = (sm == 2u || sm == 3u) && ((g_mock_uxer_shoot && !clean_ui) || g_mock_uxer_natv_card);
    int want = (sm == 4u && g_mock_uxer_pb) || want_shoot;
    if (!dst_virt) return want ? 1u : 0u;
    if (!want || bmp_w < 320u || bmp_h < 240u || rowpx < bmp_w) return 0u;
    if (fmt == 1u) ((u16 *)dst_virt)[360u * rowpx + 500u] = 0x4CEFu; /* UXER cyan badge/NATV card pixel */
    else           ((u32 *)dst_virt)[360u * rowpx + 500u] = 0xFFEECC44u;
    g_mock_uxer_paints++;
    return 1u;
}

static unsigned int mock_arcade_render_cb(void *dst_virt, unsigned int bmp_w, unsigned int bmp_h,
                                          unsigned int rowpx, unsigned int fmt, unsigned int sm) {
    if (sm != 2u && sm != 3u) return 0u;
    if (!dst_virt) return g_mock_arcade_armed ? 1u : 0u;
    if (!g_mock_arcade_armed || bmp_w < 320u || bmp_h < 240u || rowpx < bmp_w) return 0u;
    if (fmt == 1u) ((u16 *)dst_virt)[240u * rowpx + 320u] = 0x0F0Fu; /* Arcade phosphor green pixel */
    else           ((u32 *)dst_virt)[240u * rowpx + 320u] = 0xFF00FF00u;
    g_mock_arcade_paints++;
    return 1u;
}

u32 host_proxy_rec_on(void)      { return g_mock_proxy_rec_on; }
u32 host_proxy_autogate_on(void) { return g_mock_proxy_autogate; }
u32 host_movie_120p_active(void) { return g_mock_movie_120p; }
u32 host_rec_active(void)        { return g_mock_rec_active; }
int host_peer_hyp(struct w24_hyp_peer *out) {
    if (!g_mock_hyp_en) return 0;
    *out = g_mock_hyp_peer;
    return 1;
}
int host_peer_ettr(struct w24_ettr_peer *out) {
    if (!g_mock_ettr_en || g_mock_ettr_peer.active == 0u) return 0;
    *out = g_mock_ettr_peer;
    return 1;
}
slate_render_fn_t  host_peer_slate(void)  { return mock_slate_render_cb;  }
astro_render_fn_t  host_peer_astro(void)  { return mock_astro_render_cb;  }
ffx_render_fn_t    host_peer_ffx(void)    { return mock_ffx_render_cb;    }
ghost_render_fn_t  host_peer_ghost(void)  { return mock_ghost_render_cb;  }
audio_render_fn_t  host_peer_audio(void)  { return mock_audio_render_cb;  }
vitals_render_fn_t host_peer_vitals(void) { return mock_vitals_render_cb; }
fiz_render_fn_t    host_peer_fiz(void)    { return mock_fiz_render_cb;    }
uhdr_render_fn_t   host_peer_uhdr(void)   { return mock_uhdr_render_cb;   }
ibis_render_fn_t   host_peer_ibis(void)   { return mock_ibis_render_cb;   }
uxer_render_fn_t   host_peer_uxer(void)   { return mock_uxer_render_cb;   }
arcade_render_fn_t host_peer_arcade(void) { return mock_arcade_render_cb; }

int host_sfx_ghost(const u8 **out_y64x48, u32 *out_seq) {
    if (!g_sfx_ghost_ready) { *out_y64x48 = NULL; *out_seq = 0u; return 0; }
    *out_y64x48 = g_sfx_ghost_y;
    *out_seq    = g_sfx_ghost_seq;
    return 1;
}

void host_cinema_telem(u32 sm, u32 panel_kind, struct xpan_cinema_telem *out) {
    (void)sm; (void)panel_kind;
    *out = g_mock_telem;
}

int host_scope_state(u32 *out_mode, u32 *out_commits) {
    if (!g_scope_mock_present) return 0;
    if (out_mode)    *out_mode    = g_scope_mock_mode;
    if (out_commits) *out_commits = g_scope_mock_commits;
    return 1;
}

u32 host_ff60p_mode(void)        { return g_ff60p_mock_mode; }
u32 host_mlut_mode(void)         { return g_mlut_mock_mode; }
u32 host_pixel_shift_mode(void)  { return g_ps_mock_mode; }
u32 host_wake_heal_pending(void) { return g_wh_mock_pending; }

int host_w15_toast_mailbox(u32 idx, u32 *out_seq, u32 *out_accent, u32 *out_dur_ms, char out_text[36]) {
    if (idx >= 3u || !g_w15_mb[idx].present) return 0;
    *out_seq    = g_w15_mb[idx].seq;
    *out_accent = g_w15_mb[idx].accent;
    *out_dur_ms = g_w15_mb[idx].dur_ms;
    memcpy(out_text, g_w15_mb[idx].text, 36u);
    out_text[35] = '\0';
    return 1;
}

int host_fcrk_hud_pill(u32 *out_accent, u32 *out_prog_pct, u32 *out_seq, char out_text[36]) {
    if (!g_fcrk_hud.active || g_fcrk_hud.text[0] == '\0') return 0;
    *out_accent   = g_fcrk_hud.accent;
    *out_prog_pct = g_fcrk_hud.prog_pct;
    *out_seq      = g_fcrk_hud.seq;
    memcpy(out_text, g_fcrk_hud.text, 36u);
    out_text[35] = '\0';
    return 1;
}

int host_dmm_alloc(void) {
    g_dmm_alloc_calls++;
    if (g_fail_dmm_count > 0u) {
        g_fail_dmm_count--;
        return -1;
    }
    CHECK(!g_dmm_held, "double DMM alloc without free");
    g_dmm_held = 1;
    return 0;
}

void host_dmm_free(void) {
    CHECK(g_dmm_held, "DMM free without active handle");
    g_dmm_held = 0;
    g_dmm_free_calls++;
}

int host_devmem_open(void) {
    g_devmem_opens++;
    return g_fail_devmem ? -1 : 0;
}

int host_cp_dma(u32 dir, u64 cp_addr, u8 *buf, u32 len) {
    CHECK(g_dmm_held, "PCIe DMA attempted without holding DMM bounce buffer");
    CHECK((cp_addr & 63ULL) == 0ULL && (len & 63u) == 0u && len > 0u && len <= XPAN_DMM_SIZE, "DMA alignment");
    CHECK(cp_addr >= XPAN_CP_LO && (cp_addr - XPAN_CP_LO) + len <= MOCK_CP_BYTES, "CP addr range");
    u64 off = cp_addr - XPAN_CP_LO;
    if (dir == 0u) {
        g_dma_reads++;
        memcpy(buf, g_cp_img + off, len);
        return 0;
    }
    g_dma_writes++;
    g_dma_wr_seq++;
    if (g_reentrant_xpan == 1u) {
        g_reentrant_xpan = 2u;
        CHECK(xpan_commit(1533u) == 0u, "mid-DMA re-entrant 2.35:1 queued into pending_alias");
        CHECK(xpan_commit(1532u) == 0u, "mid-DMA re-entrant 65:24 coalesces over 2.35:1");
    }
    if (g_fail_dma_wr_nth != 0u && g_dma_wr_seq == g_fail_dma_wr_nth) {
        return -1;
    }
    memcpy(g_cp_img + off, buf, len);
    return 0;
}

int host_cp_cache_inv(u64 cp_addr, u32 len) {
    CHECK((cp_addr & 63ULL) == 0ULL && (len & 63u) == 0u, "ccache 64B alignment");
    g_ccache_calls++;
    g_ccache_seq++;
    if (g_fail_ccache_nth != 0u && g_ccache_seq == g_fail_ccache_nth) {
        return -1;
    }
    return 0;
}

int host_get_offbitmap(struct host_offbmp *out) {
    if (!g_fb_valid) return -1;
    out->magic = LIBOBJ_BMP_MAGIC;
    out->w     = g_fb_w;
    out->h     = g_fb_h;
    out->rowpx = g_fb_rowpx;
    out->fmt   = g_fb_fmt;
    out->virt  = (g_fb_fmt == 1u) ? (void *)g_fb16[g_fb_idx] : (void *)g_fb32[g_fb_idx];
    return 0;
}

/* Simulates Sony UX WidgetSystem rendering top/bottom HUD icons & swapping backbuffers */
static void paint_mock_hud_widgets(u32 idx, int full_clear) {
    if (g_fb_fmt == 1u) {
        u16 *fb = g_fb16[idx];
        if (full_clear) {
            memset(fb, 0, g_fb_rowpx * g_fb_h * sizeof(u16));
        } else {
            /* Partial dirty rect redraw only on x=[40..80), y=[10..30) */
            for (u32 y = 10u; y < 30u; y++) {
                for (u32 x = 40u; x < 80u; x++) fb[y * g_fb_rowpx + x] = 0x0000u;
            }
        }
        /* Opaque white HUD glyph at (50, 16) + anti-aliased alpha=8 glyph edge at (51, 16) + bottom HUD at (100, h-20) */
        fb[16u * g_fb_rowpx + 50u] = 0xFFFFu;
        fb[16u * g_fb_rowpx + 51u] = 0xFFF8u;
        fb[(g_fb_h - 20u) * g_fb_rowpx + 100u] = 0xFFFFu;
    } else {
        u32 *fb = g_fb32[idx];
        if (full_clear) {
            memset(fb, 0, g_fb_rowpx * g_fb_h * sizeof(u32));
        }
        fb[16u * g_fb_rowpx + 50u] = 0xFFFFFFFFu;
        fb[16u * g_fb_rowpx + 51u] = 0x80FFFFFFu;
        fb[(g_fb_h - 20u) * g_fb_rowpx + 100u] = 0xFFFFFFFFu;
    }
}

u32 host_stock_draw_fb(void *gfxeng, int render_widgets) {
    g_stock_draw_calls++;
    u8 force_full = gfxeng ? *((volatile u8 *)gfxeng + 0x32au) : 0u;
    if (render_widgets) {
        int full = (force_full != 0u) || !g_partial_dirty_only;
        paint_mock_hud_widgets(g_fb_idx, full);
    }
    if (gfxeng && !g_host_data.had_bars_drawn) {
        /* Stock drawFramebuffer clears +0x32a and swaps buffer */
        *((volatile u8 *)gfxeng + 0x32au) = 0u;
    }
    return 1u;
}

/* =========================================================================
 * Instruction-Level Thumb-2 Emulator for xpan_cp_c2_v1 Cave @ 0x00c2fea0
 * =========================================================================
 * Executes the ACTUAL assembled bytes in g_cp_img (0x004a8390 B.W -> 0x00c2fea0..0x004a83a0)
 * so any encoding bug in build_xpan_stills_v1.py fails immediately in host testing!
 */
static void emulate_cp_get_still_size_tail(u16 in_w, u16 in_h, u32 r6_val, u32 r4_val, u32 r5_val,
                                           u16 *out_w, u16 *out_h)
{
    u32 r[16];
    memset(r, 0, sizeof(r));
    u8 stack_mem[16];
    u8 out_mem[8];
    memset(stack_mem, 0, sizeof(stack_mem));
    memset(out_mem, 0xAA, sizeof(out_mem));
    put_le16(stack_mem + 0, in_w);
    put_le16(stack_mem + 2, in_h);

    r[4] = r4_val;
    r[5] = r5_val;
    r[6] = r6_val;
    r[8] = 0xE0000000u; /* virtual token for out_mem */
    r[13] = 0xD0000000u; /* virtual token for stack_mem */

    u32 pc = 0x004a8390u;
    u32 z_flag = 0u, c_flag = 0u;
    u32 it_cond = 0u, it_active = 0u;

    for (u32 step = 0u; step < 64u && pc != 0x004a83a0u; step++) {
        CHECK(pc >= XPAN_CP_LO && pc + 4u <= XPAN_CP_LO + MOCK_CP_BYTES, "Thumb-2 PC in CP image");
        const u8 *code = g_cp_img + (pc - XPAN_CP_LO);
        u16 hw1 = le16(code);
        u16 hw2 = le16(code + 2);

        int exec = 1;
        if (it_active) {
            /* Only IT LO (cond == 3 -> C == 0) used in cave */
            CHECK(it_cond == 3u, "expected IT LO");
            exec = (c_flag == 0u);
            it_active = 0u;
        }

        /* 32-bit Thumb-2 instructions */
        if ((hw1 & 0xF800u) == 0xF000u && (hw2 & 0xD000u) == 0x9000u) {
            /* B.W #target */
            u32 S = (hw1 >> 10u) & 1u;
            u32 imm10 = hw1 & 0x3FFu;
            u32 J1 = (hw2 >> 13u) & 1u;
            u32 J2 = (hw2 >> 11u) & 1u;
            u32 imm11 = hw2 & 0x7FFu;
            u32 I1 = (~(J1 ^ S)) & 1u;
            u32 I2 = (~(J2 ^ S)) & 1u;
            int diff = (int)((S << 24u) | (I1 << 23u) | (I2 << 22u) | (imm10 << 12u) | (imm11 << 1u));
            if (S) diff |= (int)0xFE000000u;
            if (exec) pc = (u32)((int)(pc + 4u) + diff);
            else pc += 4u;
            continue;
        }
        if (hw1 == 0xF89Du) {
            /* ldrh.w Rt, [sp, #imm12] — wait: 0xF8BD is ldrh.w, let's check both 0xF8BD! */
            CHECK(0, "unexpected 0xF89D ldrb.w instead of 0xF8BD ldrh.w");
        }
        if (hw1 == 0xF8BDu) {
            /* ldrh.w Rt, [sp, #imm12] */
            u32 rt = (hw2 >> 12u) & 0xFu;
            u32 imm12 = hw2 & 0xFFFu;
            CHECK(imm12 <= 4u, "sp offset");
            if (exec) r[rt] = le16(stack_mem + imm12);
            pc += 4u;
            continue;
        }
        if (hw1 == 0xF8A8u) {
            /* strh.w Rt, [r8, #imm12] */
            u32 rt = (hw2 >> 12u) & 0xFu;
            u32 imm12 = hw2 & 0xFFFu;
            CHECK(r[8] == 0xE0000000u && imm12 <= 4u, "r8 store offset");
            if (exec) put_le16(out_mem + imm12, (u16)(r[rt] & 0xFFFFu));
            pc += 4u;
            continue;
        }
        if ((hw1 & 0xFFF0u) == 0xFBF0u || (hw1 & 0xFFF0u) == 0xFBB0u) {
            /* udiv Rd, Rn, Rm: hw1 = 0xFBB0 | Rn, hw2 = 0xF0F0 | (Rd << 8) | Rm */
            u32 rn = hw1 & 0xFu;
            u32 rd = (hw2 >> 8u) & 0xFu;
            u32 rm = hw2 & 0xFu;
            CHECK((hw1 & 0xFFF0u) == 0xFBB0u && (hw2 & 0xF0F0u) == 0xF0F0u, "udiv encoding");
            CHECK(r[rm] != 0u, "udiv by zero");
            if (exec) r[rd] = r[rn] / r[rm];
            pc += 4u;
            continue;
        }
        if ((hw1 & 0xFBF0u) == 0xF020u && (hw2 & 0x8000u) == 0u) {
            /* bic.w Rd, Rn, #imm8 (unshifted) */
            u32 rn = hw1 & 0xFu;
            u32 rd = (hw2 >> 8u) & 0xFu;
            u32 imm8 = hw2 & 0xFFu;
            if (exec) r[rd] = r[rn] & ~imm8;
            pc += 4u;
            continue;
        }

        /* 16-bit Thumb instructions */
        if ((hw1 & 0xF800u) == 0x2800u) {
            /* cmp Rn, #imm8 */
            u32 rn = (hw1 >> 8u) & 7u;
            u32 imm8 = hw1 & 0xFFu;
            if (exec) {
                z_flag = (r[rn] == imm8) ? 1u : 0u;
                c_flag = (r[rn] >= imm8) ? 1u : 0u;
            }
            pc += 2u;
            continue;
        }
        if ((hw1 & 0xFFC0u) == 0x4280u) {
            /* cmp Rn, Rm (low regs) */
            u32 rn = hw1 & 7u;
            u32 rm = (hw1 >> 3u) & 7u;
            if (exec) {
                z_flag = (r[rn] == r[rm]) ? 1u : 0u;
                c_flag = (r[rn] >= r[rm]) ? 1u : 0u;
            }
            pc += 2u;
            continue;
        }
        if ((hw1 & 0xF000u) == 0xD000u && (hw1 & 0x0E00u) != 0x0E00u) {
            /* B<cond> #imm8 */
            u32 cond = (hw1 >> 8u) & 0xFu;
            int imm8 = (int)(signed char)(hw1 & 0xFFu);
            int take = 0;
            if (cond == 0u) take = (z_flag == 1u);       /* BEQ */
            else if (cond == 1u) take = (z_flag == 0u);  /* BNE */
            else if (cond == 3u) take = (c_flag == 0u);  /* BLO */
            else CHECK(0, "unsupported B<cond>");
            if (exec && take) pc = (u32)((int)(pc + 4u) + (imm8 << 1));
            else pc += 2u;
            continue;
        }
        if ((hw1 & 0xF800u) == 0xE000u) {
            /* unconditional 16-bit B #imm11 */
            int imm11 = (int)(hw1 & 0x7FFu);
            if (imm11 & 0x400) imm11 -= 0x800;
            if (exec) pc = (u32)((int)(pc + 4u) + (imm11 << 1));
            else pc += 2u;
            continue;
        }
        if ((hw1 & 0xF500u) == 0xB100u) {
            /* CBZ / CBNZ Rn, #imm */
            u32 nz = (hw1 >> 11u) & 1u;
            u32 i_bit = (hw1 >> 9u) & 1u;
            u32 imm5 = (hw1 >> 3u) & 0x1Fu;
            u32 rn = hw1 & 7u;
            u32 off = (i_bit << 6u) | (imm5 << 1u);
            int take = nz ? (r[rn] != 0u) : (r[rn] == 0u);
            if (exec && take) pc = pc + 4u + off;
            else pc += 2u;
            continue;
        }
        if ((hw1 & 0xF800u) == 0x4800u) {
            /* ldr Rt, [pc, #imm8*4] */
            u32 rt = (hw1 >> 8u) & 7u;
            u32 lit_va = ((pc + 4u) & ~3u) + ((u32)(hw1 & 0xFFu) << 2u);
            if (exec) r[rt] = le32(g_cp_img + (lit_va - XPAN_CP_LO));
            pc += 2u;
            continue;
        }
        if ((hw1 & 0xFFC0u) == 0x6800u) {
            /* ldr Rt, [Rn, #0] */
            u32 rt = hw1 & 7u;
            u32 rn = (hw1 >> 3u) & 7u;
            if (exec) r[rt] = le32(g_cp_img + (r[rn] - XPAN_CP_LO));
            pc += 2u;
            continue;
        }
        if ((hw1 & 0xF800u) == 0x3000u) {
            /* adds Rdn, #imm8 */
            u32 rdn = (hw1 >> 8u) & 7u;
            u32 imm8 = hw1 & 0xFFu;
            if (exec) r[rdn] += imm8;
            pc += 2u;
            continue;
        }
        if ((hw1 & 0xF800u) == 0x2000u) {
            /* movs Rd, #imm8 */
            u32 rd = (hw1 >> 8u) & 7u;
            u32 imm8 = hw1 & 0xFFu;
            if (exec) r[rd] = imm8;
            pc += 2u;
            continue;
        }
        if ((hw1 & 0xFFC0u) == 0x4340u) {
            /* muls Rdm, Rn, Rdm */
            u32 rdm = hw1 & 7u;
            u32 rn = (hw1 >> 3u) & 7u;
            if (exec) r[rdm] = r[rdm] * r[rn];
            pc += 2u;
            continue;
        }
        if (hw1 == 0xBF38u) {
            /* it lo */
            it_active = 1u;
            it_cond = 3u;
            pc += 2u;
            continue;
        }
        if ((hw1 & 0xFFC0u) == 0x4600u) {
            /* mov Rd, Rm (low regs) */
            u32 rd = hw1 & 7u;
            u32 rm = (hw1 >> 3u) & 7u;
            if (exec) r[rd] = r[rm];
            pc += 2u;
            continue;
        }
        fprintf(stderr, "Unhandled Thumb insn 0x%04x 0x%04x at PC=0x%08x\n", hw1, hw2, pc);
        exit(1);
    }

    CHECK(pc == 0x004a83a0u, "cave returned cleanly to 0x004a83a0");
    CHECK(r[4] == r4_val && r[5] == r5_val && r[6] == r6_val && r[8] == 0xE0000000u && r[13] == 0xD0000000u,
          "callee-saved registers r4..r8, sp preserved");
    *out_w = le16(out_mem + 0);
    *out_h = le16(out_mem + 2);
}

static void emulate_cp_capture_start_hook2(u16 in_w, u16 in_h, u32 r6_aspect,
                                           u16 *out_main_w, u16 *out_main_h,
                                           u16 *out_sn_w, u16 *out_sn_h,
                                           u16 *out_r5_w, u16 *out_r5_h)
{
    /* Executes ACTUAL assembled Hook 2 bytes: 0x00b0e0ac (bl #0x00c2fee4) ->
     * 0x00c2fee4 (push {r3, lr}; bl #0x00353fec; add.w r0, r4, #0x28; pop {r3, pc}) -> 0x00b0e0b0!
     * When BL hits 0x00353fec, invokes Hook 1's actual Thumb-2 GetStillImageSize emulation to
     * prove Shot #1 lockstep between main JPEG (0x0165a720) and live preview table (0x00f05aac)! */
    u32 r[16];
    memset(r, 0, sizeof(r));
    u32 stk[16];
    u32 sp_idx = 16u;
    r[4]  = 0x0171f4d8u;
    r[5]  = 0x00000002u;
    r[6]  = 0x0165a720u;
    r[7]  = 0xCAFE0007u;
    r[8]  = 0xCAFE0008u;
    r[9]  = 0xCAFE0009u;
    r[10] = 0xCAFE000Au;

    u32 pc = 0x00b0e0acu;
    u32 refresh_calls = 0u;
    u16 cached_w = 0u, cached_h = 0u;

    for (u32 step = 0u; step < 32u && pc != 0x00b0e0b0u; step++) {
        CHECK(pc >= XPAN_CP_LO && pc + 4u <= XPAN_CP_LO + MOCK_CP_BYTES, "Hook2 PC in CP image");
        const u8 *code = g_cp_img + (pc - XPAN_CP_LO);
        u16 hw1 = le16(code);
        u16 hw2 = le16(code + 2);

        if ((hw1 & 0xF800u) == 0xF000u && (hw2 & 0xD000u) == 0xD000u) {
            /* BL #target */
            u32 S = (hw1 >> 10u) & 1u;
            u32 imm10 = hw1 & 0x3FFu;
            u32 J1 = (hw2 >> 13u) & 1u;
            u32 J2 = (hw2 >> 11u) & 1u;
            u32 imm11 = hw2 & 0x7FFu;
            u32 I1 = (~(J1 ^ S)) & 1u;
            u32 I2 = (~(J2 ^ S)) & 1u;
            int diff = (int)((S << 24u) | (I1 << 23u) | (I2 << 22u) | (imm10 << 12u) | (imm11 << 1u));
            if (S) diff |= (int)0xFE000000u;
            u32 tgt = (u32)((int)(pc + 4u) + diff);
            if (tgt == 0x00353fecu) {
                /* Simulated 0x00353fec recomputing 0x0165a720 via real Hook 1 GetStillImageSize! */
                refresh_calls++;
                emulate_cp_get_still_size_tail(in_w, in_h, r6_aspect, 0u, 0u, &cached_w, &cached_h);
                r[0] = 0xDEADBEEFu; r[1] = 0xDEADBEEFu; r[2] = 0xDEADBEEFu; r[3] = 0xDEADBEEFu;
                pc += 4u;
            } else {
                r[14] = (pc + 4u) | 1u;
                pc = tgt;
            }
            continue;
        }
        if (hw1 == 0xB508u) {
            /* push {r3, lr} */
            CHECK(sp_idx >= 2u, "Hook2 stack push underflow");
            stk[--sp_idx] = r[14];
            stk[--sp_idx] = r[3];
            pc += 2u;
            continue;
        }
        if (hw1 == 0xBD08u) {
            /* pop {r3, pc} */
            CHECK(sp_idx + 2u <= 16u, "Hook2 stack pop overflow");
            r[3] = stk[sp_idx++];
            pc   = stk[sp_idx++] & ~1u;
            continue;
        }
        if (hw1 == 0xF104u && hw2 == 0x0028u) {
            /* add.w r0, r4, #0x28 */
            r[0] = r[4] + 0x28u;
            pc += 4u;
            continue;
        }
        fprintf(stderr, "Unhandled Hook2 Thumb insn 0x%04x 0x%04x at PC=0x%08x\n", hw1, hw2, pc);
        exit(1);
    }

    CHECK(pc == 0x00b0e0b0u, "Hook2 returned cleanly to 0x00b0e0b0");
    CHECK(refresh_calls == 1u, "Hook2 invoked 0x00353fec exactly once before capture memcpy");
    CHECK(sp_idx == 16u, "Hook2 stack balanced (8B AAPCS aligned)");
    CHECK(r[0] == 0x0171f500u, "Hook2 produced exact dst=0x0171f500 for memcpy");
    CHECK(r[4] == 0x0171f4d8u && r[5] == 2u && r[6] == 0x0165a720u &&
          r[7] == 0xCAFE0007u && r[8] == 0xCAFE0008u && r[9] == 0xCAFE0009u && r[10] == 0xCAFE000Au,
          "Hook2 preserved all callee-saved registers r4..r10");

    *out_main_w = cached_w;
    *out_main_h = cached_h;
    /* Read live 3:2 screenNail (row 0 col 2 = 0x00f05ab4) & Row 5 index thumb (row 5 col 2 = 0x00f05b2c) */
    *out_sn_w = le16(g_cp_img + (0x00f05ab4u - XPAN_CP_LO));
    *out_sn_h = le16(g_cp_img + (0x00f05ab6u - XPAN_CP_LO));
    *out_r5_w = le16(g_cp_img + (0x00f05b2cu - XPAN_CP_LO));
    *out_r5_h = le16(g_cp_img + (0x00f05b2eu - XPAN_CP_LO));
}

static u8 *read_file_slice(const char *path, size_t max_bytes, size_t *out_len) {
    FILE *f = fopen(path, "rb");
    if (!f) {
        fprintf(stderr, "FATAL: cannot open %s\n", path);
        exit(1);
    }
    u8 *buf = (u8 *)calloc(1, max_bytes);
    CHECK(buf != NULL, "calloc file slice");
    size_t n = fread(buf, 1, max_bytes, f);
    fclose(f);
    CHECK(n > 0x00f10000u, "binary read size");
    if (out_len) *out_len = n;
    return buf;
}

static void reset_cp_to_cold_boot_xpan_cp(const u8 *stock_cp) {
    memcpy(g_cp_img, stock_cp, MOCK_CP_BYTES);
    /* Apply xpan_cp_c2_v1 cold-boot Hook 1, Hook 2 & cave (leaving 0x00115800 == 0 and 0x00f05aac == stock!) */
    memcpy(g_cp_img + (XPAN_HOOK_LINE_CP  - XPAN_CP_LO), XPAN_HOOK_EXP64,  64u);
    memcpy(g_cp_img + (XPAN_HOOK2_LINE_CP - XPAN_CP_LO), XPAN_HOOK2_EXP64, 64u);
    memcpy(g_cp_img + (XPAN_CAVE_LINE_CP + XPAN_CAVE_OFF_IN_LINE - XPAN_CP_LO), XPAN_CAVE_EXP, XPAN_CAVE_BYTES);
    memcpy(g_cp_baseline, g_cp_img, MOCK_CP_BYTES);
}

/* Wave 40 (#339): Ver. 2.01 libInfraFsys.so /dev/mmcaa MBR-SDHC/SDXC + 0-NAND fail-closed mocks */
static int g_w40_fsys_scenario = 0;
static u32 g_w40_fsys_probes = 0u;
static u32 g_w40_fsys_nand_probes = 0u;
static u32 g_w40_fsys_mount_mask = 0u;

static int w40_mock_gdl(const char *dev) {
    g_w40_fsys_probes++;
    if (dev && strstr(dev, "nflash") != NULL) g_w40_fsys_nand_probes++;
    if (g_w40_fsys_scenario == 1) {
        /* Real Ver. 2.01 MBR SDHC/SDXC: /dev/mmca == 0, /dev/mmcaa == 'A' */
        if (dev && strcmp(dev, "/dev/mmca") == 0)  return 0;
        if (dev && strcmp(dev, "/dev/mmcaa") == 0) return 'A';
        return 0;
    }
    if (g_w40_fsys_scenario == 2) {
        /* Slot 2 / lowercase MBR SD: /dev/mmcba == 'b' */
        if (dev && strcmp(dev, "/dev/mmcba") == 0) return 'b';
        return 0;
    }
    if (g_w40_fsys_scenario == 3) {
        /* ONLY /dev/nflasha15 mounted: all 14 removable SD paths return 0! */
        if (dev && strcmp(dev, "/dev/nflasha15") == 0) return 'Z';
        return 0;
    }
    return 0;
}

static u32 w40_mock_gmd(void) { return g_w40_fsys_mount_mask; }

int main(int argc, char **argv) {
    if (argc < 3) {
        fprintf(stderr, "Usage: %s <cpapp-b.bin> <appFw.so>\n", argv[0]);
        return 2;
    }

    size_t cp_len = 0, appfw_len = 0;
    u8 *stock_cp = read_file_slice(argv[1], MOCK_CP_BYTES, &cp_len);
    g_appfw_img  = read_file_slice(argv[2], 0x05c00000u, &appfw_len);
    g_cp_img      = (u8 *)malloc(MOCK_CP_BYTES);
    g_cp_baseline = (u8 *)malloc(MOCK_CP_BYTES);
    CHECK(g_cp_img && g_cp_baseline, "alloc mock CP buffers");

    /* 1. Verify stock Ver. 2.01 cpapp-b.bin invariants before patching */
    for (u32 i = 0u; i < 64u; i++) {
        CHECK(stock_cp[(XPAN_REG_CP - XPAN_CP_LO) + i] == 0u, "0x00115800 cache line is 0 in stock");
    }
    for (u32 i = 0u; i < 112u; i++) {
        CHECK(stock_cp[(0x00c2fe90u - XPAN_CP_LO) + i] == 0u, "0x00c2fe90..ff cave slice is 0 in stock");
    }
    CHECK(memcmp(stock_cp + (XPAN_PREV_LINE_CP - XPAN_CP_LO), XPAN_PREV_STOCK192, XPAN_PREV_BYTES) == 0,
          "stock 0x00f05a80..0x00f05b3f matches XPAN_PREV_STOCK192");

    reset_cp_to_cold_boot_xpan_cp(stock_cp);
    memset(&g_host_data, 0, sizeof(g_host_data));

    /* Verify 0x00c2fe90..0x00c2fe9f remains 100% zero for evffill_c2_v1 ram_guard compatibility! */
    for (u32 i = 0u; i < 16u; i++) {
        CHECK(g_cp_img[(0x00c2fe90u - XPAN_CP_LO) + i] == 0u, "0x00c2fe90..9f untouched for evffill guard");
    }

    /* 2. Emulate real Thumb-2 cave across cold-boot Off, 65:24 XPAN, and 2.35:1 Scope! */
    static const struct {
        u16 w, h_32, h_169, exp_xpan, exp_235;
        u16 sensor_32, sensor_169;
    } dims[] = {
        { 7008u, 4672u, 3944u, 2592u, 2976u, 4672u, 3944u }, /* FF L */
        { 4608u, 3072u, 2592u, 1696u, 1968u, 3072u, 2592u }, /* FF M / APS-C L */
        { 3504u, 2336u, 1968u, 1296u, 1488u, 4672u, 3944u }, /* FF S */
        { 3072u, 2048u, 1728u, 1136u, 1312u, 3072u, 2592u }, /* APS-C M */
        { 2304u, 1536u, 1296u,  848u,  976u, 3072u, 2592u }, /* APS-C S */
    };

    /* Cold-boot (0x00115800 == 0): 100% stock pass-through across all widths & aspects */
    for (size_t i = 0; i < sizeof(dims) / sizeof(dims[0]); i++) {
        u16 ow = 0, oh = 0;
        emulate_cp_get_still_size_tail(dims[i].w, dims[i].h_32, 3u, 0u, 0u, &ow, &oh);
        CHECK(ow == dims[i].w && oh == dims[i].h_32, "cold-boot 3:2 stock parity");
        emulate_cp_get_still_size_tail(dims[i].w, dims[i].h_169, 1u, 1u, 1u, &ow, &oh);
        CHECK(ow == dims[i].w && oh == dims[i].h_169, "cold-boot 16:9 APS-C stock parity");
    }

    /* Commit Mode 1 (65:24 XPAN) and verify Thumb-2 cave, MCU-16 alignment, Bayer crop.y evenness & 4:3/1:1 bypass */
    CHECK(xpan_avail() == 0u && xpan_cond() == 1u, "Stills avail==0 & cond==1");
    xpan_set(XPAN_MODE_65_24);
    CHECK(xpan_get() == XPAN_MODE_65_24, "staged 65:24");
    CHECK(xpan_commit(1532u) == 1u, "commit 65:24 XPAN");
    CHECK(xpan_get() == XPAN_MODE_65_24 && g_host_data.cp_raw == XPAN_WORD_65_24, "active 65:24 state");

    for (size_t i = 0; i < sizeof(dims) / sizeof(dims[0]); i++) {
        u16 ow = 0, oh = 0;
        /* 3:2 FF (r6=3, r4=0, r5=0) and 3:2 APS-C (r6=3, r4=1, r5=1) */
        emulate_cp_get_still_size_tail(dims[i].w, dims[i].h_32, 3u, 0u, 0u, &ow, &oh);
        CHECK(ow == dims[i].w && oh == dims[i].exp_xpan, "65:24 3:2 FF crop");
        emulate_cp_get_still_size_tail(dims[i].w, dims[i].h_32, 3u, 1u, 1u, &ow, &oh);
        CHECK(ow == dims[i].w && oh == dims[i].exp_xpan, "65:24 3:2 APS-C crop");
        /* 16:9 FF & APS-C (r6=1) */
        emulate_cp_get_still_size_tail(dims[i].w, dims[i].h_169, 1u, 0u, 0u, &ow, &oh);
        CHECK(ow == dims[i].w && oh == dims[i].exp_xpan, "65:24 16:9 crop");
        /* C helper exact parity */
        CHECK(xpan_calc_crop_height_mcu16(dims[i].w, dims[i].h_32, 3u, XPAN_WORD_65_24) == oh, "C/Thumb parity");
        /* 16x16 4:2:0 JPEG/HEIF MCU alignment & even RGGB Bayer crop.y */
        CHECK((ow % 16u) == 0u && (oh % 16u) == 0u, "65:24 16x16 MCU alignment");
        u32 crop_y_32  = (dims[i].sensor_32  - oh) >> 1u;
        u32 crop_y_169 = (dims[i].sensor_169 - oh) >> 1u;
        CHECK((crop_y_32 % 4u) == 0u && (crop_y_169 % 4u) == 0u, "65:24 RGGB Bayer & 4:2:0 YC crop.y % 4 == 0");
    }
    /* 4:3 (r6=4) and 1:1 (r6=0) MUST pass through untouched even while 65:24 is active! */
    {
        u16 ow = 0, oh = 0;
        emulate_cp_get_still_size_tail(6240u, 4672u, 4u, 0u, 0u, &ow, &oh);
        CHECK(ow == 6240u && oh == 4672u, "4:3 untouched in 65:24 mode");
        emulate_cp_get_still_size_tail(4672u, 4672u, 0u, 0u, 0u, &ow, &oh);
        CHECK(ow == 4672u && oh == 4672u, "1:1 untouched in 65:24 mode");
        /* Degenerate w < 160 guard */
        emulate_cp_get_still_size_tail(128u, 96u, 3u, 0u, 0u, &ow, &oh);
        CHECK(ow == 128u && oh == 96u, "w < 160 guard");
    }

    /* Commit Mode 2 (2.35:1 Scope) and verify all FF/APS-C widths */
    xpan_set(XPAN_MODE_235_1);
    CHECK(xpan_commit(1533u) == 1u, "commit 2.35:1 Scope");
    CHECK(xpan_get() == XPAN_MODE_235_1 && g_host_data.cp_raw == XPAN_WORD_235_1, "active 2.35:1 state");
    for (size_t i = 0; i < sizeof(dims) / sizeof(dims[0]); i++) {
        u16 ow = 0, oh = 0;
        emulate_cp_get_still_size_tail(dims[i].w, dims[i].h_32, 3u, 0u, 0u, &ow, &oh);
        CHECK(ow == dims[i].w && oh == dims[i].exp_235, "2.35:1 3:2 crop");
        emulate_cp_get_still_size_tail(dims[i].w, dims[i].h_169, 1u, 2u, 1u, &ow, &oh);
        CHECK(ow == dims[i].w && oh == dims[i].exp_235, "2.35:1 16:9 APS-C crop");
        CHECK(xpan_calc_crop_height_mcu16(dims[i].w, dims[i].h_32, 3u, XPAN_WORD_235_1) == oh, "2.35:1 C/Thumb parity");
        CHECK((ow % 16u) == 0u && (oh % 16u) == 0u, "2.35:1 16x16 MCU alignment");
        u32 crop_y_32  = (dims[i].sensor_32  - oh) >> 1u;
        u32 crop_y_169 = (dims[i].sensor_169 - oh) >> 1u;
        CHECK((crop_y_32 % 4u) == 0u && (crop_y_169 % 4u) == 0u, "2.35:1 RGGB Bayer & 4:2:0 YC crop.y % 4 == 0");
    }

    /* Verify corrupt register word in Thumb-2 cave safely falls back to stock height */
    put_le32(g_cp_img + (XPAN_REG_CP - XPAN_CP_LO), 0x58500099u);
    {
        u16 ow = 0, oh = 0;
        emulate_cp_get_still_size_tail(7008u, 4672u, 3u, 0u, 0u, &ow, &oh);
        CHECK(ow == 7008u && oh == 4672u, "unknown reg word falls back to stock height");
    }
    put_le32(g_cp_img + (XPAN_REG_CP - XPAN_CP_LO), XPAN_WORD_235_1);

    /* 2b. Verify Hook 2 Shot #1 lockstep across Off -> 65:24 -> 2.35:1 -> Off (zero 1-shot lag!) */
    {
        static const struct {
            u32 alias; u16 exp_main_h, exp_sn_h, exp_r5_h;
        } seq[] = {
            { 1531u, 4672u, 1080u, 53u }, /* Off    */
            { 1532u, 2592u,  592u, 30u }, /* 65:24  */
            { 1533u, 2976u,  688u, 34u }, /* 2.35:1 */
            { 1531u, 4672u, 1080u, 53u }, /* Off    */
            { 1533u, 2976u,  688u, 34u }, /* Direct Off -> 2.35:1! */
            { 1532u, 2592u,  592u, 30u }, /* Direct 2.35:1 -> 65:24! */
            { 1531u, 4672u, 1080u, 53u }, /* Back to Off */
        };
        for (size_t i = 0; i < sizeof(seq) / sizeof(seq[0]); i++) {
            CHECK(xpan_commit(seq[i].alias) == 1u, "Hook2 sequence commit");
            u16 mw = 0, mh = 0, sw = 0, sh = 0, r5w = 0, r5h = 0;
            emulate_cp_capture_start_hook2(7008u, 4672u, 3u, &mw, &mh, &sw, &sh, &r5w, &r5h);
            CHECK(mw == 7008u && mh == seq[i].exp_main_h, "Hook2 Shot #1 main JPEG matches committed mode!");
            CHECK(sw == 1616u && sh == seq[i].exp_sn_h,   "Hook2 Shot #1 screenNail matches main JPEG in lockstep!");
            CHECK(r5w == 80u  && r5h == seq[i].exp_r5_h,  "Hook2 Shot #1 Row 5 index thumb matches main JPEG!");
        }
    }

    /* 3. Verify real Ver. 2.01 appFw.so Playback Aspect Classifier (0x303ff94 / 0x4c10248) */
    {
        /* 0x4c10248 in appFw.so (PT_LOAD[0] file offset == VA): 7 entries of {u16 lo, u16 hi, u32 enum_id} */
        const u8 *tbl = g_appfw_img + 0x04c10248u;
        static const struct { u32 w, h, want_enum; } pb_cases[] = {
            { 7008u, 2976u, 6u }, /* 2.35:1 FF L -> STILL_ASPECT_235_100 (6) */
            { 4608u, 1968u, 6u }, /* 2.35:1 FF M / APS-C L -> 6 */
            { 3504u, 1488u, 6u }, /* 2.35:1 FF S -> 6 */
            { 3072u, 1312u, 6u }, /* 2.35:1 APS-C M -> 6 */
            { 2304u,  976u, 6u }, /* 2.35:1 APS-C S -> 6 */
            { 1920u,  816u, 6u }, /* 2.35:1 screenNail 16:9 -> 6 */
            { 1616u,  688u, 6u }, /* 2.35:1 screenNail 3:2 -> 6 */
            { 7008u, 2592u, 7u }, /* 65:24 FF L -> arbitrary proportional letterbox (7) */
            { 4608u, 1696u, 7u }, /* 65:24 FF M -> 7 */
            { 3504u, 1296u, 7u }, /* 65:24 FF S -> 7 */
            { 1920u,  704u, 7u }, /* 65:24 screenNail 16:9 -> 7 */
            { 1616u,  592u, 7u }, /* 65:24 screenNail 3:2 -> 7 */
        };
        for (size_t i = 0; i < sizeof(pb_cases) / sizeof(pb_cases[0]); i++) {
            u32 r100 = (pb_cases[i].w * 100u) / pb_cases[i].h;
            u32 cls = 7u;
            for (u32 e = 0u; e < 7u; e++) {
                u32 lo = le16(tbl + e * 8u + 0u);
                u32 hi = le16(tbl + e * 8u + 2u);
                u32 id = le32(tbl + e * 8u + 4u);
                if (r100 >= lo && r100 <= hi) { cls = id; break; }
            }
            CHECK(cls == pb_cases[i].want_enum, "appFw.so 0x4c10248 Playback aspect classification");
        }
    }

    /* 4. Full 3x3 transition matrix + bit-exact CP RAM restoration on Off */
    for (u32 from = 0u; from < XPAN_NSTATES; from++) {
        CHECK(xpan_commit(XPAN_ALIASES[from]) == 1u, "matrix from commit");
        for (u32 to = 0u; to < XPAN_NSTATES; to++) {
            u32 cc_before = g_ccache_calls;
            xpan_set(to);
            CHECK(xpan_get() == to, "matrix staged get");
            CHECK(xpan_commit(XPAN_ALIASES[to]) == 1u, "matrix to commit");
            CHECK(xpan_get() == to, "matrix committed get");
            CHECK(g_ccache_calls == cc_before + 2u, "2 post-DMA sen_control_cache_cp flushes per commit");
            CHECK(!g_dmm_held && g_dmm_alloc_calls == g_dmm_free_calls, "0 leaked DMM handles");
            if (to == XPAN_MODE_OFF) {
                CHECK(memcmp(g_cp_img, g_cp_baseline, MOCK_CP_BYTES) == 0,
                      "100% bit-exact CP RAM restoration when Off is selected");
            }
        }
    }

    /* 5. 1,000-poll zero-DMA / zero-DMM xpan_get() audit */
    CHECK(xpan_commit(1531u) == 1u, "return to Off after 3x3 matrix");
    {
        u32 r0 = g_dma_reads, w0 = g_dma_writes, a0 = g_dmm_alloc_calls, dm0 = g_devmem_opens;
        for (u32 p = 0u; p < 1000u; p++) {
            CHECK(xpan_get() == XPAN_MODE_OFF, "1000x zero-DMA xpan_get");
        }
        CHECK(g_dma_reads == r0 && g_dma_writes == w0 && g_dmm_alloc_calls == a0 && g_devmem_opens == dm0,
              "xpan_get performed ZERO DMA, ZERO DMM, ZERO /dev/mem opens");
    }

    /* 6. Disallowed mode guards (Movie=3, Playback=4), bad alias, and CAS busy contention */
    g_sysmode = 3u;
    CHECK(xpan_avail() == 1u, "greyed out in Movie mode");
    CHECK(xpan_commit(1532u) == 0u && g_host_data.err == XPAN_ERR_BADMODE && xpan_get() == XPAN_MODE_OFF,
          "Movie commit refused cleanly");
    g_sysmode = 4u;
    CHECK(xpan_avail() == 1u, "greyed out in Playback mode");
    CHECK(xpan_commit(1533u) == 0u && g_host_data.err == XPAN_ERR_BADMODE && xpan_get() == XPAN_MODE_OFF,
          "Playback commit refused cleanly");
    g_sysmode = 2u;
    CHECK(xpan_commit(9999u) == 0u && g_host_data.err == XPAN_ERR_BADARG, "bad alias refused");

    g_host_data.busy = 1u;
    CHECK(xpan_commit(1532u) == 0u && g_host_data.busy_skip == 1u && g_host_data.busy == 1u,
          "CAS busy contention guard");
    g_host_data.busy = 0u;

    /* 7. 15 x 20ms DMM unit 0x192 retry backoff & exhaustion */
    {
        u32 sl0 = g_sleep_calls;
        g_fail_dmm_count = 15u; /* succeeds on retry #15 (attempt 15) */
        CHECK(xpan_commit(1532u) == 1u && xpan_get() == XPAN_MODE_65_24, "DMM succeeds after 15 retries");
        CHECK(g_sleep_calls == sl0 + 15u, "slept 15 x 20ms");

        g_fail_dmm_count = 16u; /* exhausts all 15 retries */
        u32 df0 = g_host_data.dmm_fail;
        CHECK(xpan_commit(1531u) == 0u && g_host_data.err == XPAN_ERR_ALLOC && g_host_data.dmm_fail == df0 + 1u,
              "DMM exhaustion refused cleanly");
        CHECK(xpan_get() == XPAN_MODE_65_24, "mode unchanged on DMM exhaustion");

        g_fail_devmem = 1;
        CHECK(xpan_commit(1531u) == 0u && g_host_data.err == XPAN_ERR_DEVMEM && !g_dmm_held,
              "devmem open failure frees DMM handle");
        g_fail_devmem = 0;
        CHECK(xpan_commit(1531u) == 1u, "return to Off");
    }

    /* 8. Pre-flight foreign-byte guards (Hook 1, Hook 2, cave, reg, preview table) */
    {
        g_cp_img[0x004a8398u - XPAN_CP_LO] ^= 0xFFu;
        CHECK(xpan_commit(1532u) == 0u && g_host_data.err == XPAN_ERR_HOOKGUARD, "foreign Hook 1 byte refused");
        g_cp_img[0x004a8398u - XPAN_CP_LO] ^= 0xFFu;

        g_cp_img[0x00b0e0acu - XPAN_CP_LO] ^= 0xFFu;
        CHECK(xpan_commit(1532u) == 0u && g_host_data.err == XPAN_ERR_HOOKGUARD, "foreign Hook 2 byte refused");
        g_cp_img[0x00b0e0acu - XPAN_CP_LO] ^= 0xFFu;

        g_cp_img[0x00c2fea4u - XPAN_CP_LO] ^= 0xFFu;
        CHECK(xpan_commit(1532u) == 0u && g_host_data.err == XPAN_ERR_CAVEGUARD, "foreign cave byte refused");
        g_cp_img[0x00c2fea4u - XPAN_CP_LO] ^= 0xFFu;

        g_cp_img[0x00115800u - XPAN_CP_LO] = 0x77u;
        CHECK(xpan_commit(1532u) == 0u && g_host_data.err == XPAN_ERR_REGGUARD, "foreign reg word refused");
        g_cp_img[0x00115800u - XPAN_CP_LO] = 0x00u;

        g_cp_img[0x00115810u - XPAN_CP_LO] = 0x01u;
        CHECK(xpan_commit(1532u) == 0u && g_host_data.err == XPAN_ERR_REGGUARD, "non-zero reg tail refused");
        g_cp_img[0x00115810u - XPAN_CP_LO] = 0x00u;

        g_cp_img[0x00f05ab0u - XPAN_CP_LO] ^= 0x01u; /* 4:3 slot [1] must never be modified */
        CHECK(xpan_commit(1532u) == 0u && g_host_data.err == XPAN_ERR_PREVGUARD, "foreign preview byte refused");
        g_cp_img[0x00f05ab0u - XPAN_CP_LO] ^= 0x01u;
    }

    /* 9. Mid-write DMA & sen_control_cache_cp fault-injection transactional rollback */
    {
        /* Off -> 65:24: step 1 writes preview, step 2 writes reg. Fail step 2 DMA & step 2 ccache! */
        g_dma_wr_seq = 0u; g_fail_dma_wr_nth = 2u;
        CHECK(xpan_commit(1532u) == 0u && g_host_data.err == XPAN_ERR_WRITE, "step 2 DMA fault detected");
        g_fail_dma_wr_nth = 0u;
        CHECK(xpan_get() == XPAN_MODE_OFF && memcmp(g_cp_img, g_cp_baseline, MOCK_CP_BYTES) == 0,
              "100% transactional rollback to Off after step 2 DMA fault");

        g_ccache_seq = 0u; g_fail_ccache_nth = 2u;
        CHECK(xpan_commit(1533u) == 0u && g_host_data.err == XPAN_ERR_WRITE, "step 2 ccache fault detected");
        g_fail_ccache_nth = 0u;
        CHECK(xpan_get() == XPAN_MODE_OFF && memcmp(g_cp_img, g_cp_baseline, MOCK_CP_BYTES) == 0,
              "100% transactional rollback to Off after step 2 ccache fault");

        /* 65:24 -> Off: step 1 writes reg=0, step 2 restores preview. Fail step 2 DMA -> rolls back to 65:24! */
        CHECK(xpan_commit(1532u) == 1u, "enter 65:24");
        u8 *snap_xpan = (u8 *)malloc(MOCK_CP_BYTES);
        CHECK(snap_xpan != NULL, "alloc snap_xpan");
        memcpy(snap_xpan, g_cp_img, MOCK_CP_BYTES);

        g_dma_wr_seq = 0u; g_fail_dma_wr_nth = 2u;
        CHECK(xpan_commit(1531u) == 0u && g_host_data.err == XPAN_ERR_WRITE, "Off step 2 DMA fault detected");
        g_fail_dma_wr_nth = 0u;
        CHECK(xpan_get() == XPAN_MODE_65_24 && memcmp(g_cp_img, snap_xpan, MOCK_CP_BYTES) == 0,
              "100% transactional rollback to 65:24 after Off step 2 DMA fault");
        free(snap_xpan);

        CHECK(xpan_commit(1531u) == 1u && memcmp(g_cp_img, g_cp_baseline, MOCK_CP_BYTES) == 0, "clean Off");
    }

    /* 10. Exhaustive RGBA4444 idempotence proof (all 65,536 pixel values) + EVF/LCD OSD framing bar tests */
    for (u32 px = 0u; px <= 0xFFFFu; px++) {
        u16 once  = xpan_blend_rgba4444_over_black((u16)px);
        u16 twice = xpan_blend_rgba4444_over_black(once);
        CHECK((once & 0x000Fu) == 0x000Fu && twice == once, "f(f(px)) == f(px) across all 65,536 RGBA4444 values");
    }

    {
        u8 fake_gfxeng[0x400];
        memset(fake_gfxeng, 0, sizeof(fake_gfxeng));

        /* Geometry check on Rear LCD (3:2, 640x480) vs OLED EVF (4:3, 640x480 & 1024x768) */
        CHECK(xpan_calc_bar_height(480u, 3u, 2u, XPAN_MODE_65_24) == 107u, "Rear LCD 65:24 bar_h == 107");
        CHECK(xpan_calc_bar_height(480u, 3u, 2u, XPAN_MODE_235_1) ==  87u, "Rear LCD 2.35:1 bar_h == 87");
        CHECK(xpan_calc_bar_height(480u, 4u, 3u, XPAN_MODE_65_24) == 122u, "OLED EVF 480p 65:24 bar_h == 122");
        CHECK(xpan_calc_bar_height(480u, 4u, 3u, XPAN_MODE_235_1) == 104u, "OLED EVF 480p 2.35:1 bar_h == 104");
        CHECK(xpan_calc_bar_height(768u, 4u, 3u, XPAN_MODE_65_24) == 195u, "OLED EVF 768p 65:24 bar_h == 195");
        CHECK(xpan_calc_bar_height(768u, 4u, 3u, XPAN_MODE_235_1) == 166u, "OLED EVF 768p 2.35:1 bar_h == 166");

        /* Render 65:24 on Rear LCD (sid=0, RGBA4444 640x480), including 60 fps Toast + partial dirty redraw */
        g_sysmode = 2u; g_active_sid = 0u;
        g_fb_w = 640u; g_fb_h = 480u; g_fb_rowpx = 640u; g_fb_fmt = 1u; g_fb_idx = 0u;
        g_clock_ms = 10000ULL;
        memset(&g_host_data, 0, sizeof(g_host_data));
        memset(g_peers, 0, sizeof(g_peers));
        CHECK(xpan_commit(1532u) == 1u, "commit 65:24 for OSD test");
        CHECK(xpan_hook_draw_fb(fake_gfxeng) == 1u, "draw frame 0 LCD 65:24");
        CHECK(g_fb16[0][10u * 640u + 10u]  == XPAN_RGBA4444_BLACK, "top black bar painted");
        CHECK(g_fb16[0][106u * 640u + 10u] == XPAN_RGBA4444_GUIDE, "top 1px guide line at y=106");
        CHECK(g_fb16[0][107u * 640u + 10u] == 0x0000u,             "center viewport y=107 transparent");
        CHECK(g_fb16[0][372u * 640u + 10u] == 0x0000u,             "center viewport y=372 transparent");
        CHECK(g_fb16[0][373u * 640u + 10u] == XPAN_RGBA4444_GUIDE, "bottom 1px guide line at y=373");
        CHECK(g_fb16[0][470u * 640u + 10u] == XPAN_RGBA4444_BLACK, "bottom black bar painted");
        /* HUD glyphs inside top & bottom bars preserved! */
        CHECK(g_fb16[0][16u * 640u + 50u]  == 0xFFFFu, "opaque white top HUD glyph preserved");
        CHECK(g_fb16[0][16u * 640u + 51u]  == 0x888Fu, "AA alpha=8 HUD edge blended cleanly once");
        CHECK(g_fb16[0][460u * 640u + 100u]== 0xFFFFu, "bottom HUD glyph preserved");

        /* Let initial toast expire cleanly (1800 ms + 2-FB clear_ticks wipe) while 65:24 bars remain active */
        g_clock_ms += 1900ULL;
        CHECK(xpan_hook_draw_fb(fake_gfxeng) == 1u, "toast expires cleanly while bars stay active (FB0)");
        CHECK(xpan_hook_draw_fb(fake_gfxeng) == 1u, "toast 2nd buffer wipe while bars stay active (FB1)");
        CHECK(g_host_data.toast_active == 0u && g_host_data.clear_ticks == 0u, "toast expired & 2-FB wiped");

        /* Partial dirty rect pass on same buffer: AA edge at (51,16) MUST NOT double-darken! */
        g_fb16[0][16u * 640u + 51u] = 0x888Fu; /* simulate non-dirty HUD edge outside dirty rect */
        g_partial_dirty_only = 1;
        g_host_data.dirty_boost = 0u;
        CHECK(xpan_hook_draw_fb(fake_gfxeng) == 1u, "partial dirty redraw frame");
        CHECK(g_fb16[0][16u * 640u + 51u] == 0x888Fu && g_fb16[0][106u * 640u + 10u] == XPAN_RGBA4444_GUIDE,
              "partial dirty redraw is 100% idempotent on AA HUD edges and guide lines");
        g_partial_dirty_only = 0;

        /* Switch to OLED EVF (sid=1, ABGR8888 1024x768) in 2.35:1 */
        g_active_sid = 1u; g_fb_w = 1024u; g_fb_h = 768u; g_fb_rowpx = 1024u; g_fb_fmt = 2u;
        CHECK(xpan_commit(1533u) == 1u, "commit 2.35:1 for EVF test");
        g_clock_ms += 100ULL;
        CHECK(xpan_hook_draw_fb(fake_gfxeng) == 1u, "draw EVF 1024x768 ABGR8888 2.35:1");
        CHECK(strcmp((const char *)g_host_data.toast_text, "PANO: 2.35:1 \xC2\xB7 7008x2976") == 0,
              "2.35:1 EVF toast text exact match");
        CHECK(g_fb32[0][10u * 1024u + 10u]  == XPAN_ABGR8888_BLACK, "EVF top black bar");
        CHECK(g_fb32[0][165u * 1024u + 10u] == XPAN_ABGR8888_GUIDE, "EVF top 1px guide y=165");
        CHECK(g_fb32[0][166u * 1024u + 10u] == 0x00000000u,         "EVF center viewport transparent");
        CHECK(g_fb32[0][602u * 1024u + 10u] == XPAN_ABGR8888_GUIDE, "EVF bottom 1px guide y=602");
        CHECK(g_fb32[0][16u * 1024u + 50u]  == 0xFFFFFFFFu,         "EVF HUD glyph preserved");

        /* Enter Focus Magnifier (sid=15) or Menu (0x2e1) mid-toast -> immediate dismiss + 2-FB 0x12e478 wipe! */
        u32 fd_before = g_full_dirty_calls;
        g_active_sid = 15u;
        g_fb_idx = 0u;
        (void)xpan_hook_draw_fb(fake_gfxeng);
        CHECK(g_host_data.toast_active == 0u && g_host_data.clear_ticks == 1u &&
              g_fb32[0][10u * 1024u + 10u] == 0x00000000u,
              "FB 0 wiped cleanly & toast dismissed upon entering Focus Magnifier");
        g_fb_idx = 1u;
        g_fb32[1][10u * 1024u + 10u] = XPAN_ABGR8888_BLACK;
        (void)xpan_hook_draw_fb(fake_gfxeng);
        CHECK(g_host_data.clear_ticks == 0u && g_fb32[1][10u * 1024u + 10u] == 0x00000000u &&
              g_full_dirty_calls == fd_before + 2u,
              "FB 1 wiped cleanly on second frame with 2x libObj 0x12e478 full-dirty calls");

        /* Return to Off */
        g_active_sid = 0u;
        CHECK(xpan_commit(1531u) == 1u, "final return to Off");
    }

    /* 11. Wave 11 ScreenManager Top-Most Z-Order Priority Audit (appFw + 0x1e4bd4c / 0x1e77454) */
    {
        u64 view9[9];
        u64 ctrl3[3];
        u32 sid3[3];
        memset(view9, 0, sizeof(view9));
        memset(ctrl3, 0, sizeof(ctrl3));
        sid3[0] = 0u; sid3[1] = 0x4b7u; sid3[2] = 0x4b7u;

        /* Pure base LiveView (ctrl[0] != 0, view[0][0] != 0, sid[0] = 0) */
        view9[0] = 0x7f001000ULL;
        ctrl3[0] = 0x7f002000ULL;
        CHECK(xpan_resolve_scrmgr_top_sid(view9, ctrl3, sid3) == 0u, "pure base LiveView returns sid=0");

        /* Main Menu (0x2e1) / Fn Menu (0xc4) stacked at Group 0 f18=1 (sm+0x2f0) WHILE sid[0] still 0 */
        view9[1] = 0x7f003000ULL;
        CHECK(xpan_resolve_scrmgr_top_sid(view9, ctrl3, sid3) == 0x2e1u,
              "Group 0 f18=1 Menu/Fn overlay suppresses LiveView even if sid[0]==0");
        view9[1] = 0ULL;

        /* Fn sub-overlay stacked at Group 0 f18=2 (sm+0x2f8) */
        view9[2] = 0x7f003800ULL;
        CHECK(xpan_resolve_scrmgr_top_sid(view9, ctrl3, sid3) == 0x2e1u,
              "Group 0 f18=2 sub-overlay suppresses LiveView");
        view9[2] = 0ULL;

        /* Group 1 modal/caution dialog (0x31a) stacked on top of LiveView (ctrl[0] STILL non-zero!) */
        ctrl3[1] = 0x7f004000ULL;
        sid3[1]  = 0x31au;
        CHECK(xpan_resolve_scrmgr_top_sid(view9, ctrl3, sid3) == 0x31au,
              "Group 1 modal dialog overrides underlying non-zero ctrl[0] LiveView!");
        CHECK(xpan_liveview_panel_aspect(0x31au, 0, 0) == 0u, "dialog sid 0x31a excluded from LiveView");
        ctrl3[1] = 0ULL;

        /* Group 2 system overlay stacked on top of LiveView */
        ctrl3[2] = 0x7f005000ULL;
        sid3[2]  = 0x35cu;
        CHECK(xpan_resolve_scrmgr_top_sid(view9, ctrl3, sid3) == 0x35cu,
              "Group 2 system overlay overrides Group 0 LiveView");
    }

    /* 12. Wave 11 Straight-Alpha Porter-Duff & 60 fps Cinema OSD Toast Engine Full Suite Verification */
    {
        /* Over transparent video (da=0): dark glass keeps translucent alpha (224), RGB unmuddied */
        u32 glass_over_vid = xpan_over_abgr8888(0x00000000u, 12u, 14u, 19u, 224u);
        CHECK(((glass_over_vid >> 24u) & 0xFFu) == 224u && (glass_over_vid & 0xFFu) == 12u,
              "translucent dark glass over transparent video");
        /* Over opaque XPAN black bar (da=255 / 0xF): 50% faded white NEVER punches a transparent hole! */
        u32 fade_over_bar32 = xpan_over_abgr8888(XPAN_ABGR8888_BLACK, 255u, 255u, 255u, 128u);
        u16 fade_over_bar16 = xpan_over_rgba4444(XPAN_RGBA4444_BLACK, 255u, 255u, 255u, 128u);
        CHECK(((fade_over_bar32 >> 24u) & 0xFFu) == 255u && (fade_over_bar16 & 0x000Fu) == 0x000Fu,
              "fading toast over XPAN black bar keeps alpha == 100% opaque (0 video bleed-through!)");

        u8 fake_gfxeng[0x400];
        memset(fake_gfxeng, 0, sizeof(fake_gfxeng));
        memset(&g_host_data, 0, sizeof(g_host_data));
        memset(g_peers, 0, sizeof(g_peers));
        g_peers[XPAN_PEER_OG].present   = 1; g_peers[XPAN_PEER_OG].last   = 1u; g_peers[XPAN_PEER_OG].alias = 578u;
        g_peers[XPAN_PEER_FILM].present = 1; g_peers[XPAN_PEER_FILM].last = 0u;
        g_peers[XPAN_PEER_DSQ].present  = 1; g_peers[XPAN_PEER_DSQ].last  = 0u;
        g_peers[XPAN_PEER_SFX].present  = 1; g_peers[XPAN_PEER_SFX].last  = 0u;

        g_sysmode = 2u; g_active_sid = 0u; g_cl_val = 0u; g_cl_inh = 0u;
        g_fb_w = 640u; g_fb_h = 480u; g_fb_rowpx = 640u; g_fb_fmt = 1u; g_fb_idx = 0u;
        g_clock_ms = 50000ULL;

        /* (a) First LiveView entry triggers 1.5s boot banner "A7C II UNLOCKED * RAM SUITE" (even with Pano Crop Off!) */
        CHECK(xpan_hook_draw_fb(fake_gfxeng) == 1u, "boot banner frame 0 (t=0 ms)");
        CHECK(g_host_data.toast_active == 1u && g_host_data.toast_dur_ms == 1500u &&
              strcmp((const char *)g_host_data.toast_text, "A7C II UNLOCKED \xC2\xB7 RAM SUITE") == 0,
              "1.5s boot banner armed on first LiveView frame");

        g_clock_ms += 500ULL; /* hold phase (t=500 ms) */
        CHECK(xpan_hook_draw_fb(fake_gfxeng) == 1u, "boot banner hold phase (t=500 ms)");
        /* Center of top pill (x=320, y=56) has non-transparent toast pixels; center AF (320, 240) untouched! */
        CHECK(g_fb16[0][56u * 640u + 320u] != 0x0000u && g_fb16[0][240u * 640u + 320u] == 0x0000u,
              "boot pill rendered at top-center while center AF viewport stays 100% clear");

        /* Expire boot banner at t=1500 ms -> 2-FB clean wipe leaves ZERO ghost pixels on both FB0 & FB1! */
        g_clock_ms += 1050ULL;
        g_fb_idx = 0u;
        (void)xpan_hook_draw_fb(fake_gfxeng);
        CHECK(g_host_data.toast_active == 0u && g_host_data.clear_ticks == 1u &&
              g_fb16[0][56u * 640u + 320u] == 0x0000u,
              "boot banner expired & wiped FB0 cleanly");
        g_fb_idx = 1u;
        g_fb16[1][56u * 640u + 320u] = 0xFFFFu; /* stale pixel on FB1 */
        (void)xpan_hook_draw_fb(fake_gfxeng);
        CHECK(g_host_data.clear_ticks == 0u && g_fb16[1][56u * 640u + 320u] == 0x0000u,
              "boot banner wiped FB1 cleanly (zero ghosting!)");

        /* (b) Switch Film Roll inside Main Menu (sid=0x2e1) -> toast waits until return to LiveView! */
        g_active_sid = 0x2e1u;
        g_peers[XPAN_PEER_FILM].last = 2u; /* Kodak / Cine 6 */
        g_peers[XPAN_PEER_FILM].ok++;
        g_cl_val = 4u; /* VV2 -> Kodak Portra 400 */
        (void)xpan_hook_draw_fb(fake_gfxeng);
        CHECK(g_host_data.toast_pending == 1u && g_host_data.toast_active == 0u &&
              g_fb16[1][56u * 640u + 320u] == 0x0000u,
              "toast queued in Menu WITHOUT drawing over Menu or burning timer!");

        g_clock_ms += 3000ULL; /* user spends 3 full seconds in Menu before returning to LiveView! */
        g_active_sid = 0u;     /* return to LiveView */
        g_fb_idx = 0u;
        CHECK(xpan_hook_draw_fb(fake_gfxeng) == 1u, "toast starts fresh upon returning to LiveView");
        CHECK(g_host_data.toast_active == 1u &&
              strcmp((const char *)g_host_data.toast_text, "KODAK PORTRA 400") == 0 &&
              g_host_data.toast_accent == XPAN_ACCENT_GOLD,
              "KODAK PORTRA 400 toast plays fresh for full 1.8s on LiveView entry!");

        /* (c) Live Creative Look switches across Kodak & Fuji rolls + Movie mode (sysmode=3) Open Gate! */
        g_clock_ms += 200ULL;
        g_cl_val = 18u; /* FL3 -> CineStill 800T */
        (void)xpan_hook_draw_fb(fake_gfxeng);
        CHECK(strcmp((const char *)g_host_data.toast_text, "CINESTILL 800T") == 0, "FL3 -> CINESTILL 800T");

        g_peers[XPAN_PEER_FILM].last = 1u; /* Fuji / Ricoh 6 */
        g_peers[XPAN_PEER_FILM].ok++;
        g_cl_val = 5u; /* FL -> Fuji Classic Neg */
        (void)xpan_hook_draw_fb(fake_gfxeng);
        CHECK(strcmp((const char *)g_host_data.toast_text, "FUJI CLASSIC NEG") == 0 &&
              g_host_data.toast_accent == XPAN_ACCENT_TEAL, "FL on Roll 1 -> FUJI CLASSIC NEG");

        /* Switch to Movie LiveView (sysmode=3) + Open Gate / CinemaScope + Movie mode-guard warning! */
        g_sysmode = 3u;
        g_peers[XPAN_PEER_OG].alias = 1541u;
        g_peers[XPAN_PEER_OG].last  = 4u;
        g_peers[XPAN_PEER_OG].ok++;
        (void)xpan_hook_draw_fb(fake_gfxeng);
        CHECK(g_host_data.toast_active == 1u &&
              strcmp((const char *)g_host_data.toast_text, "5.7K 2.4:1 \xC2\xB7 FLIP TO MOVIE") == 0,
              "Movie mode 60 fps OSD toast renders 5.7K 2.4:1 * FLIP TO MOVIE");

        /* Attempt Stills-only Open Gate / Pano Crop switch while in Movie mode -> SWITCH IN STILLS MODE warning! */
        g_peers[XPAN_PEER_OG].err = 1u;
        g_peers[XPAN_PEER_OG].fail++;
        (void)xpan_hook_draw_fb(fake_gfxeng);
        CHECK(strcmp((const char *)g_host_data.toast_text, "SWITCH IN STILLS MODE") == 0 &&
              g_host_data.toast_accent == XPAN_ACCENT_WARN,
              "Stills-only switch attempt in Movie pops SWITCH IN STILLS MODE warning!");

        /* Double Exposure Frame 1 armed & Frame 2 blended toasts */
        g_sysmode = 2u;
        g_peers[XPAN_PEER_SFX].last  = 4u;
        g_peers[XPAN_PEER_SFX].extra = 1u;
        (void)xpan_hook_draw_fb(fake_gfxeng);
        CHECK(strcmp((const char *)g_host_data.toast_text, "DOUBLE EXP \xC2\xB7 FRAME 1 ARMED") == 0,
              "Double Exposure Frame 1 armed toast");
        g_peers[XPAN_PEER_SFX].extra = 0u;
        (void)xpan_hook_draw_fb(fake_gfxeng);
        CHECK(strcmp((const char *)g_host_data.toast_text, "DOUBLE EXP \xC2\xB7 33MP BLENDED") == 0,
              "Double Exposure Frame 2 blended toast");

        /* (d) Wave 14: og_menu OG_ERR_CP_RELOADED (19) -> immediate 3.0s RED/WARN OSD Toast! */
        g_peers[XPAN_PEER_OG].err = PEER_OG_ERR_CP_RELOADED;
        g_peers[XPAN_PEER_OG].fail++;
        (void)xpan_hook_draw_fb(fake_gfxeng);
        CHECK(g_host_data.toast_active == 1u &&
              g_host_data.toast_accent == XPAN_ACCENT_WARN &&
              g_host_data.toast_dur_ms == XPAN_TOAST_WARN_MS &&
              strcmp((const char *)g_host_data.toast_text, "CP RELOADED - RE-APPLY SUITE") == 0,
              "og_menu OG_ERR_CP_RELOADED (19) fires 3.0s RED/WARN CP RELOADED toast!");

        /* (e) Wave 14: Pano Crop pending_alias coalescing + per-commit confirmation toast (even same mode!) */
        g_clock_ms += 4000ULL;
        (void)xpan_hook_draw_fb(fake_gfxeng);
        (void)xpan_hook_draw_fb(fake_gfxeng);
        g_reentrant_xpan = 1u;
        u32 bs0 = g_host_data.busy_skip;
        CHECK(xpan_commit(1531u) == 1u && g_reentrant_xpan == 2u, "pending_alias coalescing ran final 65:24");
        CHECK(g_host_data.busy_skip == bs0 + 2u && xpan_get() == XPAN_MODE_65_24,
              "mid-DMA 2.35:1->65:24 coalesced cleanly onto 65:24 XPAN!");
        (void)xpan_hook_draw_fb(fake_gfxeng);
        CHECK(strcmp((const char *)g_host_data.toast_text, "PANO: 65:24 XPAN \xC2\xB7 7008x2592") == 0,
              "Pano Crop 65:24 confirmation toast exact match");

        /* Re-confirming active mode still surfaces confirmation toast (ok_cnt watcher) */
        g_clock_ms += 2500ULL;
        (void)xpan_hook_draw_fb(fake_gfxeng);
        (void)xpan_hook_draw_fb(fake_gfxeng);
        CHECK(xpan_commit(1532u) == 1u, "re-confirm 65:24 succeeds");
        (void)xpan_hook_draw_fb(fake_gfxeng);
        CHECK(g_host_data.toast_active == 1u &&
              strcmp((const char *)g_host_data.toast_text, "PANO: 65:24 XPAN \xC2\xB7 7008x2592") == 0,
              "re-confirming Pano Crop fires immediate confirmation toast");

        /* (f) Wave 14: CP reloaded to stock while Pano Crop was 65:24 -> self-heals mode=Off, wipes bars,
         *     makes 0 CP writes, returns XPAN_ERR_CP_RELOADED (12), and fires RED CP RELOADED toast! */
        memcpy(g_cp_img, stock_cp, MOCK_CP_BYTES); /* Exact WBI CP reload to stock cpapp-b.bin! */
        u32 wr_before = g_dma_writes;
        g_clock_ms += 2500ULL;
        (void)xpan_hook_draw_fb(fake_gfxeng);
        CHECK(xpan_commit(1533u) == 0u && g_host_data.err == XPAN_ERR_CP_RELOADED,
              "stock CP Hook 1 detected as XPAN_ERR_CP_RELOADED (12)");
        CHECK(g_dma_writes == wr_before && xpan_get() == XPAN_MODE_OFF && g_host_data.last == XPAN_MODE_OFF,
              "CP reload makes 0 CP writes and self-heals Pano Crop to Off!");
        CHECK(g_host_data.clear_ticks == 2u, "CP reload arms 2-FB clear_ticks to wipe stuck framing bars!");
        (void)xpan_hook_draw_fb(fake_gfxeng);
        CHECK(g_host_data.toast_active == 1u &&
              g_host_data.toast_accent == XPAN_ACCENT_WARN &&
              g_host_data.toast_dur_ms == XPAN_TOAST_WARN_MS &&
              strcmp((const char *)g_host_data.toast_text, "CP RELOADED - RE-APPLY SUITE") == 0,
              "CP reload in xpan_stills overrides PANO: OFF with RED CP RELOADED toast!");

        /* Verify Hook 2 stock and zeroed cave ALSO map to XPAN_ERR_CP_RELOADED (not foreign!) */
        memcpy(g_cp_img, g_cp_baseline, MOCK_CP_BYTES);
        memcpy(g_cp_img + (XPAN_HOOK2_LINE_CP - XPAN_CP_LO), XPAN_HOOK2_STOCK64, 64u);
        CHECK(xpan_commit(1532u) == 0u && g_host_data.err == XPAN_ERR_CP_RELOADED,
              "stock Hook 2 detected as XPAN_ERR_CP_RELOADED");
        memcpy(g_cp_img, g_cp_baseline, MOCK_CP_BYTES);
        memset(g_cp_img + (XPAN_CAVE_LINE_CP - XPAN_CP_LO) + XPAN_CAVE_OFF_IN_LINE, 0, XPAN_CAVE_BYTES);
        CHECK(xpan_commit(1532u) == 0u && g_host_data.err == XPAN_ERR_CP_RELOADED,
              "zeroed cave detected as XPAN_ERR_CP_RELOADED");
        memcpy(g_cp_img, g_cp_baseline, MOCK_CP_BYTES);

        /* Clean PANO: OFF toast after returning to normal patched CP */
        CHECK(xpan_commit(1532u) == 1u && xpan_commit(1531u) == 1u, "restore 65:24 -> Off");
        (void)xpan_hook_draw_fb(fake_gfxeng);
        CHECK(strcmp((const char *)g_host_data.toast_text, "PANO: OFF \xC2\xB7 3:2 FULL") == 0,
              "Pano Crop Off confirmation toast exact match");
    }

    /* 13. Wave 15 Lock-Free Frame Guides Dispatch + False Color Suppression + Peer Toast Mailboxes */
    {
        u8 fake_gfxeng[0x400];
        memset(fake_gfxeng, 0, sizeof(fake_gfxeng));
        memset(&g_host_data, 0, sizeof(g_host_data));
        memset(&g_fg_host_data, 0, sizeof(g_fg_host_data));
        memset(g_peers, 0, sizeof(g_peers));
        memset(g_w15_mb, 0, sizeof(g_w15_mb));
        memset(&g_fcrk_hud, 0, sizeof(g_fcrk_hud));
        g_fg_present = 0;
        g_scope_fc_active = 0u;
        g_sysmode = 3u; /* Movie LiveView */
        g_active_sid = 0u; /* 3:2 LCD */
        g_fb_w = 640u; g_fb_h = 480u; g_fb_rowpx = 640u; g_fb_fmt = 1u; g_fb_idx = 0u;
        g_clock_ms = 90000ULL;

        /* (a) Absent frame_guides_c2_v1 -> graceful no-op (0 fg_draws, boot toast still works) */
        CHECK(xpan_hook_draw_fb(fake_gfxeng) == 1u, "absent frame_guides: boot frame succeeds");
        CHECK(g_host_data.fg_draws == 0u && g_host_data.had_fg_drawn == 0u, "absent frame_guides: 0 fg_draws");
        g_clock_ms += 2000ULL;
        (void)xpan_hook_draw_fb(fake_gfxeng);
        (void)xpan_hook_draw_fb(fake_gfxeng);

        /* (b) Load frame_guides_c2_v1 + Movie 3:2 Open Gate -> Dual 2.39:1 + 9:16 with 50% Matte! */
        g_fg_present = 1;
        g_peers[XPAN_PEER_OG].present = 1;
        g_peers[XPAN_PEER_OG].last    = 1u; /* 3:2 Open Gate */
        fg_set(FG_MODE_239_AND_9_16);
        CHECK(fg_commit(3214u) == 1u, "commit 2.39+9:16 via Leaf 1 ENTER");
        CHECK(xpan_hook_draw_fb(fake_gfxeng) == 1u, "Wave 15 live dispatch to real fg_render_offbitmap");
        CHECK(g_host_data.fg_draws == 1u && g_host_data.had_fg_drawn == 1u && g_fg_host_data.render_calls == 1u,
              "fg_render_offbitmap invoked via lock-free hook");
        CHECK(strcmp((const char *)g_host_data.toast_text, "DUAL \xC2\xB7 2.39 + 9:16") == 0 &&
              g_host_data.toast_accent == XPAN_ACCENT_CYAN,
              "Frame Guides toast fired on mode change");
        /* Verify 50% matte outside 2.39:1 (10,10)=0x0008, HUD (50,16)=0xFFFF preserved, 2.39:1 hairline (100,90)=0xEEEF,
           9:16 cyan corner bracket (200,1)=0x7EFF, AND toast painted ON TOP at (320,56)! */
        CHECK(g_fb16[0][10u * 640u + 10u] == 0x0008u, "50%% matte rendered via xpan_hook_draw_fb");
        CHECK(g_fb16[0][16u * 640u + 50u] == 0xFFFFu, "Sony HUD preserved under Frame Guides matte");
        CHECK(g_fb16[0][90u * 640u + 100u] == 0xEEEFu, "Primary 2.39:1 hairline rendered");
        CHECK(g_fb16[0][1u * 640u + 200u] == 0x7EFFu, "Secondary 9:16 dual bracket rendered OVER matte");
        g_clock_ms += 200ULL; /* advance past 160 ms cubic ease-in to full opacity */
        CHECK(xpan_hook_draw_fb(fake_gfxeng) == 1u, "toast hold phase ON TOP of Frame Guides");
        CHECK(g_fb16[0][56u * 640u + 320u] != 0x0008u && g_fb16[0][56u * 640u + 320u] != 0x0000u,
              "Cinema OSD Toast composited ON TOP of Frame Guides matte!");

        /* (c) Change Matte to 75% (alias 3237) -> fires GOLD "MATTE * 75%" toast + paints 0x000C matte! */
        g_clock_ms += 100ULL;
        CHECK(fg_matte_commit(3237u) == 1u, "commit 75%% matte");
        CHECK(xpan_hook_draw_fb(fake_gfxeng) == 1u, "render 75%% matte");
        CHECK(strcmp((const char *)g_host_data.toast_text, "MATTE \xC2\xB7 75%") == 0 &&
              g_host_data.toast_accent == XPAN_ACCENT_GOLD,
              "Matte toast fires with '%' glyph cleanly");
        CHECK(g_fb16[0][10u * 640u + 10u] == 0x000Cu, "75%% matte pixel == 0x000C");

        /* (d) False Color active (scope_osd mode=4) -> matte auto-suppressed (0x0000), hairlines preserved! */
        g_scope_fc_active = 1u;
        g_clock_ms += 2000ULL; /* expire toast first */
        (void)xpan_hook_draw_fb(fake_gfxeng);
        (void)xpan_hook_draw_fb(fake_gfxeng);
        CHECK(g_fb16[0][10u * 640u + 10u] == 0x0000u, "False Color suppresses matte darkening");
        CHECK(g_fb16[0][90u * 640u + 100u] == 0xEEEFu, "False Color keeps 2.39:1 primary hairline");
        CHECK(g_fb16[0][1u * 640u + 200u] == 0x7EFFu, "False Color keeps 9:16 secondary bracket");
        g_scope_fc_active = 0u;

        /* (e) Stills XPAN 65:24 + Frame Guides 9:16 coexistence -> XPAN bars (y<107) + guides strictly inside y=107..373! */
        g_sysmode = 2u;
        CHECK(xpan_commit(1532u) == 1u, "Stills XPAN 65:24 active");
        fg_set(FG_MODE_9_16_VERT);
        CHECK(fg_commit(3217u) == 1u, "commit 9:16 Vert");
        g_clock_ms += 2000ULL;
        (void)xpan_hook_draw_fb(fake_gfxeng);
        CHECK(g_fb16[0][10u * 640u + 10u] == XPAN_RGBA4444_BLACK, "XPAN top bar stays opaque black");
        CHECK(g_fb16[0][106u * 640u + 10u] == XPAN_RGBA4444_GUIDE, "XPAN guide line preserved");
        CHECK(g_fb16[0][120u * 640u + 10u] == 0x000Cu, "Frame Guides 75%% matte inside active XPAN strip");
        CHECK(xpan_commit(1531u) == 1u, "XPAN Off");

        /* (f) Enter Menu (sid=0x2e1) -> Frame Guides suppressed & 2-FB wiped cleanly! */
        g_sysmode = 3u;
        g_active_sid = 0x2e1u;
        g_fb_idx = 0u;
        (void)xpan_hook_draw_fb(fake_gfxeng);
        CHECK(g_host_data.had_fg_drawn == 0u && g_host_data.clear_ticks == 1u &&
              g_fb16[0][120u * 640u + 10u] == 0x0000u,
              "Menu entry suppresses Frame Guides and wipes FB0 cleanly");
        g_fb_idx = 1u;
        (void)xpan_hook_draw_fb(fake_gfxeng);
        CHECK(g_host_data.clear_ticks == 0u, "FB1 wiped cleanly on Menu frame 2");

        /* (g) Wave 15 Peer Toast Mailboxes (#288 focus_rack 'FCRK' & #290 mlut_ram 'MLTR')! */
        g_active_sid = 0u;
        fg_set(FG_MODE_OFF);
        CHECK(fg_commit(3209u) == 1u, "commit Guides Off");
        g_w15_mb[0].present = 1; g_w15_mb[0].seq = 1u; g_w15_mb[0].accent = XPAN_ACCENT_TEAL;
        g_w15_mb[0].dur_ms = 1600u; strcpy(g_w15_mb[0].text, "FOCUS RACK * A -> B 2.0S");
        (void)xpan_hook_draw_fb(fake_gfxeng);
        CHECK(g_host_data.toast_active == 1u && g_host_data.toast_accent == XPAN_ACCENT_TEAL &&
              g_host_data.toast_dur_ms == 1600u &&
              strcmp((const char *)g_host_data.toast_text, "FOCUS RACK * A -> B 2.0S") == 0,
              "focus_rack ('FCRK') lock-free toast mailbox dispatched cleanly");

        g_w15_mb[1].present = 1; g_w15_mb[1].seq = 1u; g_w15_mb[1].accent = XPAN_ACCENT_GOLD;
        g_w15_mb[1].dur_ms = 2000u; strcpy(g_w15_mb[1].text, "LUT * KODAK 2383 D65");
        (void)xpan_hook_draw_fb(fake_gfxeng);
        CHECK(g_host_data.toast_active == 1u && g_host_data.toast_accent == XPAN_ACCENT_GOLD &&
              g_host_data.toast_dur_ms == 2000u &&
              strcmp((const char *)g_host_data.toast_text, "LUT * KODAK 2383 D65") == 0,
              "mlut_ram ('MLTR') lock-free toast mailbox dispatched cleanly");

        /* (h) Wave 15.2 Composition Grid SOLO (Frame Guides=Off -> Golden Section renders on full 3:2 Open Gate + toast!) */
        g_fb_idx = 0u;
        g_clock_ms += 2500ULL;
        (void)xpan_hook_draw_fb(fake_gfxeng);
        (void)xpan_hook_draw_fb(fake_gfxeng);
        fg_grid_set(FG_GRID_GOLDEN_SECTION);
        CHECK(fg_grid_commit(1190u) == 1u, "commit Golden Section (alias 1190)");
        u32 prev_fg_draws = g_host_data.fg_draws;
        CHECK(xpan_hook_draw_fb(fake_gfxeng) == 1u, "xpan_hook_draw_fb dispatches solo Composition Grid when Guides=Off");
        CHECK(g_host_data.fg_draws == prev_fg_draws + 1u && g_host_data.had_fg_drawn == 1u,
              "solo Golden Section rendered cleanly via xpan_hook_draw_fb");
        CHECK(g_host_data.toast_active == 1u && g_host_data.toast_accent == XPAN_ACCENT_GOLD &&
              strcmp((const char *)g_host_data.toast_text, "GRID \xC2\xB7 GOLDEN SECTION") == 0,
              "Golden Section 60 fps Cinema OSD toast exact match");
        /* Verify Golden Section vertical line at x=244 (0.381966*639) is warm ivory-gold 0xFEBC! */
        CHECK(g_fb16[0][200u * 640u + 244u] == 0xFEBCu, "Solo Golden Section pixel at (244,200) == 0xFEBC");

        /* (i) Switch through ALL 22 active Master Atlas Composition Grids (1..22, incl. 16..22 6-bit fg_key check)! */
        const struct { u32 alias; const char *toast; } grid_toasts[] = {
            { 1189u, "GRID \xC2\xB7 RULE OF THIRDS" },
            { 1190u, "GRID \xC2\xB7 GOLDEN SECTION" },
            { 1191u, "GRID \xC2\xB7 SPIRAL SECTION R" },
            { 1192u, "GRID \xC2\xB7 SPIRAL SECTION L" },
            { 1193u, "GRID \xC2\xB7 FIBONACCI MATRIX" },
            { 1194u, "GRID \xC2\xB7 DYNAMIC SYMMETRY" },
            { 1195u, "GRID \xC2\xB7 DIAGONAL PHI" },
            { 1196u, "GRID \xC2\xB7 GOLDEN TRI R" },
            { 1197u, "GRID \xC2\xB7 GOLDEN TRI L" },
            { 1198u, "GRID \xC2\xB7 HARMONIOUS TRI" },
            { 1199u, "GRID \xC2\xB7 COMPOUND CURVE S" },
            { 1200u, "GRID \xC2\xB7 PYRAMID" },
            { 1201u, "GRID \xC2\xB7 CIRCULAR" },
            { 1202u, "GRID \xC2\xB7 L-ARRANGEMENT" },
            { 1203u, "GRID \xC2\xB7 RADIAL" },
            { 1204u, "GRID \xC2\xB7 DIAGONAL" },
            { 1205u, "GRID \xC2\xB7 V-ARRANGEMENT" },
            { 1206u, "GRID \xC2\xB7 FOCAL MASS" },
            { 1207u, "GRID \xC2\xB7 CROSS" },
            { 1208u, "GRID \xC2\xB7 VANISHING POINT" },
            { 1209u, "GRID \xC2\xB7 FRAMING DEPTH" },
            { 1210u, "GRID \xC2\xB7 LEADING LINES" },
        };
        u32 seen_keys[22];
        for (size_t gi = 0; gi < sizeof(grid_toasts) / sizeof(grid_toasts[0]); gi++) {
            u32 old_key = g_host_data.last_fg_key;
            g_clock_ms += 100ULL;
            CHECK(fg_grid_commit(grid_toasts[gi].alias) == 1u, "commit composition grid preset");
            CHECK(xpan_hook_draw_fb(fake_gfxeng) == 1u, "render composition grid preset");
            CHECK(g_host_data.last_fg_key != old_key, "fg_key updates on every composition grid change");
            seen_keys[gi] = g_host_data.last_fg_key;
            for (size_t pj = 0; pj < gi; pj++) {
                CHECK(seen_keys[pj] != seen_keys[gi], "fg_key unique across all 22 active composition grids (no 4-bit wrap!)");
            }
            CHECK(strcmp((const char *)g_host_data.toast_text, grid_toasts[gi].toast) == 0,
                  "composition grid Cinema OSD toast matches preset");
        }

        /* (j) Turn Composition Grid Off (alias 1188) -> fires "GRID * OFF" toast + 2-FB clean wipe after expiry! */
        g_clock_ms += 100ULL;
        CHECK(fg_grid_commit(1188u) == 1u, "commit Composition Grid Off");
        (void)xpan_hook_draw_fb(fake_gfxeng);
        CHECK(strcmp((const char *)g_host_data.toast_text, "GRID \xC2\xB7 OFF") == 0, "GRID middot OFF toast fires");
        g_clock_ms += 2500ULL;
        g_fb_idx = 0u; (void)xpan_hook_draw_fb(fake_gfxeng);
        g_fb_idx = 1u; (void)xpan_hook_draw_fb(fake_gfxeng);
        CHECK(g_host_data.had_fg_drawn == 0u && g_host_data.clear_ticks == 0u &&
              g_fb16[0][200u * 640u + 244u] == 0x0000u,
              "Composition Grid Off wipes both OffBitmaps cleanly with zero residual pixels");

        /* (k) Track C #307 Extension 1: Film Rolls v2 Toast Mailbox (0x5A22440 'FILM', suppresses legacy double-toast!) */
        g_peers[XPAN_PEER_FILM].present = 1;
        g_peers[XPAN_PEER_FILM].last    = 1u;
        g_peers[XPAN_PEER_FILM].ok++;
        g_w15_mb[2].present = 1;
        g_w15_mb[2].seq     = 1u;
        g_w15_mb[2].accent  = XPAN_ACCENT_TEAL;
        g_w15_mb[2].dur_ms  = 2200u;
        strcpy(g_w15_mb[2].text, "FUJI 6 OK * PICK FL/VV2/IN/SH");
        u32 trig_before = g_host_data.toast_triggers;
        g_fb_idx = 0u;
        (void)xpan_hook_draw_fb(fake_gfxeng);
        CHECK(g_host_data.toast_triggers == trig_before + 1u, "FILM v2 mailbox fires ONCE (legacy fallback suppressed!)");
        CHECK(g_host_data.toast_active == 1u && g_host_data.toast_accent == XPAN_ACCENT_TEAL &&
              g_host_data.toast_dur_ms == 2200u &&
              strcmp((const char *)g_host_data.toast_text, "FUJI 6 OK * PICK FL/VV2/IN/SH") == 0,
              "FILM v2 rich toast mailbox dispatched cleanly");
        g_clock_ms += 2500ULL;
        (void)xpan_hook_draw_fb(fake_gfxeng);
        (void)xpan_hook_draw_fb(fake_gfxeng);

        /* (l) Track C #307 Extension 2: Focus Rack LiveView Armed HUD Pill (bottom-center + progress + 2-FB wipe!) */
        g_fcrk_hud.active   = 1;
        g_fcrk_hud.accent   = XPAN_ACCENT_TEAL;
        g_fcrk_hud.prog_pct = 50u;
        g_fcrk_hud.seq      = 1u;
        strcpy(g_fcrk_hud.text, "[RACK A->B 50%]");
        g_fb_idx = 0u;
        CHECK(xpan_hook_draw_fb(fake_gfxeng) == 1u, "Focus Rack HUD pill renders in LiveView");
        CHECK(g_host_data.had_fcrk_hud == 1u && g_host_data.fcrk_hud_draws == 1u &&
              g_host_data.last_fcrk_hud_seq == 1u, "Focus Rack HUD pill telemetry updated");
        /* Bottom-center y0 = 480 - 22 - 44 = 414 -> pill y=414..435 (0 px overlap with Sony bottom bar y=438..479!) */
        CHECK(g_fb16[0][425u * 640u + 320u] != 0x0000u && g_fb16[0][240u * 640u + 320u] == 0x0000u &&
              g_fb16[0][438u * 640u + 320u] == 0x0000u && g_fb16[0][439u * 640u + 320u] == 0x0000u,
              "Focus Rack HUD pill painted cleanly at y=414..435 with 0 px Sony bottom-bar overlap & clear AF");
        /* Update HUD pill with no progress bar (0xFFFFFFFFu) and '[A+B READY] TAP=RACK' */
        g_fcrk_hud.prog_pct = 0xFFFFFFFFu;
        g_fcrk_hud.seq      = 2u;
        strcpy(g_fcrk_hud.text, "[A+B READY] TAP=RACK");
        CHECK(xpan_hook_draw_fb(fake_gfxeng) == 1u && g_host_data.last_fcrk_hud_seq == 2u,
              "Focus Rack HUD pill updates cleanly on hud_seq bump");
        /* Disarm HUD pill -> 2-FB clean wipe leaves 0 residual pixels on both FB0 and FB1! */
        g_fcrk_hud.active = 0;
        g_fb_idx = 0u; (void)xpan_hook_draw_fb(fake_gfxeng);
        g_fb_idx = 1u; (void)xpan_hook_draw_fb(fake_gfxeng);
        CHECK(g_host_data.had_fcrk_hud == 0u && g_host_data.clear_ticks == 0u &&
              g_fb16[0][429u * 640u + 320u] == 0x0000u,
              "Disarmed Focus Rack HUD pill wipes both OffBitmaps cleanly!");

        /* (m) Wave 17: Native-Grade Top-Center Micro-Status Pill + Scope & LiveComp Toasts! */
        g_sysmode = 3u; g_active_sid = 0u;
        g_peers[XPAN_PEER_OG].present = 1; g_peers[XPAN_PEER_OG].last = 2u; /* OG 5.7K */
        g_peers[XPAN_PEER_FILM].present = 1; g_peers[XPAN_PEER_FILM].last = 1u; /* FUJI */
        g_ff60p_mock_mode = 1u; /* FF60 */
        g_scope_mock_present = 1; g_scope_mock_mode = 9u; g_scope_mock_commits = 1u; /* EL Zone S-Log3 */
        g_fb_idx = 0u;
        (void)xpan_hook_draw_fb(fake_gfxeng);
        CHECK(g_host_data.toast_active == 1u &&
              strcmp((const char *)g_host_data.toast_text, "SCOPE \xC2\xB7 EL ZONE S-LOG3") == 0,
              "Wave 17 EL Zone scope change fires instant toast!");
        /* While toast is active, Micro-Status Pill yields cleanly (0 overlap at y=35!) */
        CHECK(g_host_data.had_status_pill == 0u, "Micro-Status Pill yields while toast is animating");
        /* Let toast expire -> Micro-Status Pill appears cleanly at y=52..64 (100% below Sony STBY/0:00 at y=4..44!) */
        g_clock_ms += 2500ULL;
        g_fb_idx = 0u;
        CHECK(xpan_hook_draw_fb(fake_gfxeng) == 1u, "Micro-Status Pill renders after toast expires");
        CHECK(g_host_data.had_status_pill == 1u && g_host_data.status_pill_draws >= 1u &&
              g_fb16[0][35u * 640u + 320u] == 0x0000u &&
              g_fb16[0][57u * 640u + 320u] != 0x0000u &&
              g_fb16[0][240u * 640u + 320u] == 0x0000u,
              "Wave 18 Micro-Status Pill sits at y=52..64 (0 overlap with Sony STBY/0:00 at y=35 & center AF!)");
        /* Wave 33.2 Default-ON: DISP -> No Disp. Info (sid==2) keeps enabled Status Pill visible by default;
         * explicit Stage-2 swipe_clean_mute==1 cleanly hides it! */
        g_active_sid = 2u;
        g_host_data.swipe_clean_mute = 0u;
        g_fb_idx = 0u; (void)xpan_hook_draw_fb(fake_gfxeng);
        CHECK(g_host_data.had_status_pill == 1u && g_fb16[0][57u * 640u + 320u] != 0x0000u,
              "W33.2 Default-ON: DISP No-Info (sid=2) keeps enabled Micro-Status Pill visible!");
        g_host_data.swipe_clean_mute = 1u;
        g_fb_idx = 0u; (void)xpan_hook_draw_fb(fake_gfxeng);
        g_fb_idx = 1u; (void)xpan_hook_draw_fb(fake_gfxeng);
        CHECK(g_host_data.had_status_pill == 0u && g_fb16[0][57u * 640u + 320u] == 0x0000u,
              "W33.2 Stage-2 Swipe: swipe_clean_mute==1 cleanly hides Micro-Status Pill!");
        g_host_data.swipe_clean_mute = 0u;
        g_active_sid = 0u;
        /* Astro Night Red (mode 10): fires WARN toast & hides Micro-Status Pill for 0 glare! */
        g_scope_mock_mode = 10u; g_scope_mock_commits = 2u;
        (void)xpan_hook_draw_fb(fake_gfxeng);
        CHECK(strcmp((const char *)g_host_data.toast_text, "SCOPE \xC2\xB7 ASTRO NIGHT RED") == 0 &&
              g_host_data.toast_accent == XPAN_ACCENT_WARN,
              "Wave 17 Astro Night Red fires crimson WARN toast");
        g_clock_ms += 2500ULL;
        g_fb_idx = 0u; (void)xpan_hook_draw_fb(fake_gfxeng);
        g_fb_idx = 1u; (void)xpan_hook_draw_fb(fake_gfxeng);
        CHECK(g_host_data.had_status_pill == 0u && g_fb16[0][57u * 640u + 320u] == 0x0000u,
              "Micro-Status Pill auto-hides in Astro Night Red for 0 scotopic glare!");

        /* Stills mode: turn scope Off first, then test Live Composite stack toast + COMP 3 pill + Onion-Skin Ghost + Gallery Frame! */
        g_sysmode = 2u; g_scope_mock_mode = 0u; g_scope_mock_commits = 3u;
        g_peers[XPAN_PEER_FILM].last = 0u; g_ff60p_mock_mode = 0u;
        (void)xpan_hook_draw_fb(fake_gfxeng);
        CHECK(strcmp((const char *)g_host_data.toast_text, "SCOPE \xC2\xB7 OFF") == 0, "SCOPE middot OFF toast fires cleanly");
        g_peers[XPAN_PEER_SFX].present = 1; g_peers[XPAN_PEER_SFX].last = 7u; g_peers[XPAN_PEER_SFX].extra = 3u;
        memset(g_sfx_ghost_y, 200, sizeof(g_sfx_ghost_y));
        g_sfx_ghost_ready = 1; g_sfx_ghost_seq = 1u;
        (void)xpan_hook_draw_fb(fake_gfxeng);
        CHECK(strcmp((const char *)g_host_data.toast_text, "LIVE COMP \xC2\xB7 3 FRAMES STACKED") == 0 &&
              g_host_data.toast_accent == XPAN_ACCENT_GOLD,
              "Wave 17 Live Composite stack toast displays live frame count!");
        g_clock_ms += 2500ULL;
        g_fb_idx = 0u; (void)xpan_hook_draw_fb(fake_gfxeng);
        CHECK(g_host_data.had_status_pill == 1u && g_fb16[0][57u * 640u + 320u] != 0x0000u &&
              g_host_data.had_sfx_prev == 1u && g_fb16[0][240u * 640u + 320u] != 0x0000u,
              "Wave 18 Live Composite renders COMP 3 pill at y=57 AND translucent Onion-Skin Ghost over center!");
        /* Wave 18 Gallery Frame (sfx_mode=8) live museum mat preview (border painted, center untouched!) */
        g_peers[XPAN_PEER_SFX].last = 8u; g_peers[XPAN_PEER_SFX].extra = 0u; g_sfx_ghost_ready = 0;
        g_clock_ms += 2500ULL;
        g_fb_idx = 0u; (void)xpan_hook_draw_fb(fake_gfxeng);
        g_clock_ms += 2500ULL;
        g_fb_idx = 0u; (void)xpan_hook_draw_fb(fake_gfxeng);
        CHECK(g_host_data.had_sfx_prev == 1u && g_fb16[0][4u * 640u + 4u] != 0x0000u &&
              g_fb16[0][240u * 640u + 320u] == 0x0000u,
              "Wave 18 Gallery Frame live preview draws warm archival mat border and keeps center 100% transparent!");
        /* Return to all-stock -> 2-FB wipe & 0 pixels drawn! */
        g_peers[XPAN_PEER_SFX].last = 0u; g_peers[XPAN_PEER_SFX].extra = 0u;
        g_scope_mock_present = 0;
        g_fb_idx = 0u; (void)xpan_hook_draw_fb(fake_gfxeng);
        g_fb_idx = 1u; (void)xpan_hook_draw_fb(fake_gfxeng);
        CHECK(g_host_data.had_status_pill == 0u && g_host_data.had_sfx_prev == 0u && g_host_data.clear_ticks == 0u &&
              g_fb16[0][57u * 640u + 320u] == 0x0000u && g_fb16[0][4u * 640u + 4u] == 0x0000u,
              "All-stock state wipes Micro-Status Pill & Live FX Previews completely (0 pixels, 0 overhead!)");
    }

    /* 13. Wave 19 Visual Digital Twin Defects (#339) + Ghost Seqlock (#344) + Cinema Telemetry Pro HUD */
    {
        u8 fake_gfxeng[0x400];
        memset(fake_gfxeng, 0, sizeof(fake_gfxeng));
        memset(&g_host_data, 0, sizeof(g_host_data));
        memset(g_peers, 0, sizeof(g_peers));
        memset(&g_mock_telem, 0, sizeof(g_mock_telem));
        g_mock_telem.imager_temp_c = XPAN_TEMP_INVALID;
        g_mock_telem.board_temp_c  = XPAN_TEMP_INVALID;
        g_fg_present = 0; g_scope_mock_present = 0; g_ff60p_mock_mode = 0u;
        memset(&g_fcrk_hud, 0, sizeof(g_fcrk_hud));
        memset(g_w15_mb, 0, sizeof(g_w15_mb));
        g_host_data.toast_watch_init = 1u; /* skip boot banner */
        g_host_data.watch_cl_val = g_cl_val;

        /* 13a. Bit-exact 0-division quantizer: ((v * 15 + 135) >> 8) == (v + 8) / 17 for ALL v in [0..255] */
        for (u32 v = 0u; v <= 255u; v++) {
            CHECK(((v * 15u + 135u) >> 8u) == ((v + 8u) / 17u),
                  "Wave 19 0-div RGBA4444 quantizer matches (v+8)/17 bit-exact for all 0..255");
        }

        /* 13b. Wave 33.2 Default-ON Cinema Overlays: enabled overlays render IMMEDIATELY on DISP=NO_INFO
         * (sid 2/4/9/10/11 & PRM_disp_mode=NO_INFO=1) without waiting for a swipe, and ONLY hide on
         * explicit Stage-2 Swipe Clean View (swipe_clean_mute==1), HUD=Off, or MONITOR_OFF (6)! */
        g_sysmode = 2u; g_fb_w = 640u; g_fb_h = 480u; g_fb_rowpx = 640u; g_fb_fmt = 1u; g_fb_idx = 0u;
        g_host_data.swipe_clean_mute = 0u; g_host_data.hud_mode = XPAN_HUD_ACTIVE_MODS;
        g_peers[XPAN_PEER_SFX].present = 1; g_peers[XPAN_PEER_SFX].last = 3u; /* 800T grain */
        const u32 clean_sids[] = { 2u, 4u, 9u, 10u, 11u };
        for (u32 si = 0u; si < 5u; si++) {
            g_active_sid = clean_sids[si];
            g_fb_w = (clean_sids[si] == 4u || clean_sids[si] == 10u) ? 1024u : 640u;
            g_fb_h = (clean_sids[si] == 4u || clean_sids[si] == 10u) ? 768u  : 480u;
            g_fb_rowpx = g_fb_w;
            memset(g_fb16[0], 0, sizeof(g_fb16[0]));
            (void)xpan_hook_draw_fb(fake_gfxeng);
            CHECK(g_host_data.had_status_pill == 1u && g_host_data.had_sfx_prev == 1u,
                  "W33.2 Default-ON: DISP=NO_INFO sid (2/4/9/10/11) renders enabled overlays immediately!");
        }
        /* PRM_disp_mode == NO_INFO (1) STILL renders immediately by default; MONITOR_OFF (6) suppresses 0 px! */
        g_fb_w = 640u; g_fb_h = 480u; g_fb_rowpx = 640u; g_active_sid = 0u;
        g_mock_telem.focal_mm = 35u; g_mock_telem.aperture_x10 = 14u; g_mock_telem.imager_temp_c = 42; g_mock_telem.batt_mv = 7820u;
        g_mock_telem.disp_mode = XPAN_DISP_NO_INFO;
        memset(g_fb16[0], 0, sizeof(g_fb16[0]));
        (void)xpan_hook_draw_fb(fake_gfxeng);
        CHECK(g_host_data.had_status_pill == 1u && g_host_data.had_sfx_prev == 1u,
              "W33.2 Default-ON: PRM_disp_mode==NO_INFO (1) renders enabled overlays immediately without swipe!");
        g_mock_telem.disp_mode = XPAN_DISP_MON_OFF;
        memset(g_fb16[0], 0, sizeof(g_fb16[0]));
        (void)xpan_hook_draw_fb(fake_gfxeng);
        CHECK(g_host_data.had_status_pill == 0u && g_host_data.had_sfx_prev == 0u,
              "W33.2 MONITOR_OFF: PRM_disp_mode==MONITOR_OFF (6) suppresses all overlays (0 px!)");
        /* Preserve Gallery Frame (8) & armed Ghost (4) on sid=9 as well! */
        g_mock_telem.disp_mode = 0u;
        g_active_sid = 9u;
        g_peers[XPAN_PEER_SFX].last = 8u; /* Gallery Frame */
        memset(g_fb16[0], 0, sizeof(g_fb16[0]));
        (void)xpan_hook_draw_fb(fake_gfxeng);
        CHECK(g_host_data.had_sfx_prev == 1u && g_host_data.had_status_pill == 1u &&
              g_fb16[0][4u * 640u + 4u] != 0x0000u,
              "W33.2 Default-ON: sid=9 preserves Gallery Frame & Status Pill immediately");
        g_peers[XPAN_PEER_SFX].last = 4u; g_peers[XPAN_PEER_SFX].extra = 1u;
        memset(g_sfx_ghost_y, 200, sizeof(g_sfx_ghost_y));
        g_sfx_ghost_ready = 1; g_sfx_ghost_seq = 2u;
        memset(g_fb16[0], 0, sizeof(g_fb16[0]));
        (void)xpan_hook_draw_fb(fake_gfxeng);
        g_clock_ms += 2500ULL; /* expire DOUBLE EXP ARMED toast so Zone A Status Pill displays */
        (void)xpan_hook_draw_fb(fake_gfxeng);
        CHECK(g_host_data.had_sfx_prev == 1u && g_host_data.had_status_pill == 1u &&
              g_fb16[0][240u * 640u + 320u] != 0x0000u,
              "W33.2 Default-ON: sid=9 preserves armed Onion-Skin Ghost & Status Pill immediately");
        g_sfx_ghost_ready = 0; g_peers[XPAN_PEER_SFX].extra = 0u;
        memset(&g_mock_telem, 0, sizeof(g_mock_telem));
        g_mock_telem.imager_temp_c = XPAN_TEMP_INVALID; g_mock_telem.board_temp_c = XPAN_TEMP_INVALID;

        /* 13c. Defect 4 [HIGH]: Anamorphic 1.33x (bh=60px) & 1.6x (bh=90px) exact 3:2 LCD PAR & 4:3 EVF scaling */
        g_active_sid = 0u; g_fb_w = 640u; g_fb_h = 480u; g_fb_rowpx = 640u; g_fb_fmt = 2u;
        g_peers[XPAN_PEER_SFX].last = 5u; /* Anamorphic 1.33x (2.00:1) */
        g_peers[XPAN_PEER_DSQ].present = 1; g_peers[XPAN_PEER_DSQ].last = 0u;
        memset(g_fb32[0], 0, sizeof(g_fb32[0]));
        xpan_paint_sfx_live_preview(g_fb32[0], 640u, 480u, 640u, 2u, 3u, 2u, 5u, 0u, 0, NULL);
        CHECK(g_fb32[0][59u * 640u + 320u] == 0xC0F8BD38u && g_fb32[0][60u * 640u + 320u] == 0u &&
              g_fb32[0][420u * 640u + 320u] == 0xC0F8BD38u && g_fb32[0][419u * 640u + 320u] == 0u,
              "Defect 4: Anamorphic 1.33x on 640x480 3:2 LCD draws exact bh=60px (2.00:1, 0.0% error!)");
        /* Full hook draw with A1.33 pill active keeps y=59 cyan framing line 100% unbroken at x=320! */
        g_host_data.toast_active = 0u; g_host_data.toast_pending = 0u;
        g_fb_fmt = 2u; g_fb_idx = 0u;
        memset(g_fb32[0], 0, 640u * 480u * sizeof(u32));
        CHECK(xpan_hook_draw_fb(fake_gfxeng) == 1u && g_host_data.had_status_pill == 1u &&
              g_fb32[0][59u * 640u + 320u] == 0xC0F8BD38u && g_fb32[0][68u * 640u + 320u] != 0u,
              "Defect 4+: A1.33 pill nudges cleanly to y=62..74, leaving y=59 cyan line 100% unbroken at x=320!");
        g_fb_fmt = 1u;

        memset(g_fb32[0], 0, sizeof(g_fb32[0]));
        xpan_paint_sfx_live_preview(g_fb32[0], 640u, 480u, 640u, 2u, 3u, 2u, 6u, 0u, 0, NULL);
        CHECK(g_fb32[0][89u * 640u + 320u] == 0xC0F8BD38u && g_fb32[0][90u * 640u + 320u] == 0u &&
              g_fb32[0][390u * 640u + 320u] == 0xC0F8BD38u && g_fb32[0][389u * 640u + 320u] == 0u,
              "Defect 4: Anamorphic 1.6x on 640x480 3:2 LCD draws exact bh=90px (2.40:1, 0.0% error!)");

        memset(g_fb32[0], 0, sizeof(g_fb32[0]));
        xpan_paint_sfx_live_preview(g_fb32[0], 1024u, 768u, 1024u, 2u, 4u, 3u, 5u, 0u, 0, NULL);
        CHECK(g_fb32[0][127u * 1024u + 512u] == 0xC0F8BD38u && g_fb32[0][128u * 1024u + 512u] == 0u &&
              g_fb32[0][640u * 1024u + 512u] == 0xC0F8BD38u,
              "Defect 4: Anamorphic 1.33x on 1024x768 4:3 EVF draws exact bh=128px (2.00:1!)");

        memset(g_fb32[0], 0, sizeof(g_fb32[0]));
        xpan_paint_sfx_live_preview(g_fb32[0], 1024u, 768u, 1024u, 2u, 4u, 3u, 6u, 0u, 0, NULL);
        CHECK(g_fb32[0][170u * 1024u + 512u] == 0xC0F8BD38u && g_fb32[0][171u * 1024u + 512u] == 0u &&
              g_fb32[0][597u * 1024u + 512u] == 0xC0F8BD38u,
              "Defect 4: Anamorphic 1.6x on 1024x768 4:3 EVF draws exact bh=171px (2.404:1!)");

        /* 13d. Defect 5 [MEDIUM]: Cinema Toast stays strictly y>=46 (480p) & y>=78 (EVF) across t=0..dur_ms */
        const u32 toast_ts[] = { 0u, 10u, 45u, 80u, 160u, 500u, 1650u, 1750u };
        for (u32 ti = 0u; ti < sizeof(toast_ts) / sizeof(toast_ts[0]); ti++) {
            memset(g_fb16[0], 0, 640u * 480u * sizeof(u16));
            xpan_paint_toast_on_offbitmap(g_fb16[0], 640u, 480u, 640u, 1u, "RACK SPEED * MED 2.5S",
                                          XPAN_ACCENT_CYAN, toast_ts[ti], 1800u);
            u32 top_hit = 0u;
            for (u32 y = 0u; y < 46u; y++)
                for (u32 x = 0u; x < 640u; x++)
                    if (g_fb16[0][y * 640u + x] != 0u) top_hit++;
            CHECK(top_hit == 0u, "Defect 5: LCD 640x480 Cinema Toast has 0 px in y=0..45 (STBY/REC clear!)");

            memset(g_fb16[0], 0, 1024u * 768u * sizeof(u16));
            xpan_paint_toast_on_offbitmap(g_fb16[0], 1024u, 768u, 1024u, 1u, "RACK SPEED * MED 2.5S",
                                          XPAN_ACCENT_CYAN, toast_ts[ti], 1800u);
            top_hit = 0u;
            for (u32 y = 0u; y < 78u; y++)
                for (u32 x = 0u; x < 1024u; x++)
                    if (g_fb16[0][y * 1024u + x] != 0u) top_hit++;
            CHECK(top_hit == 0u, "Defect 5: EVF 1024x768 Cinema Toast has 0 px in y=0..77 (STBY/REC clear!)");
        }

        /* 13e. Defect 6 [LOW]: Focus Rack bottom pill margin=44*scale -> 0 px in Sony bottom bar (LCD & EVF) */
        memset(g_fb16[0], 0, 640u * 480u * sizeof(u16));
        xpan_paint_hud_pill_on_offbitmap(g_fb16[0], 640u, 480u, 640u, 1u, "[A SET] SET B", XPAN_ACCENT_GOLD, 0xFFFFFFFFu);
        {
            u32 bot_hit = 0u, min_y = 480u, max_y = 0u;
            for (u32 y = 0u; y < 480u; y++) {
                for (u32 x = 0u; x < 640u; x++) {
                    if (g_fb16[0][y * 640u + x] != 0u) {
                        if (y < min_y) min_y = y;
                        if (y > max_y) max_y = y;
                        if (y >= 438u) bot_hit++;
                    }
                }
            }
            CHECK(bot_hit == 0u && min_y == 410u && max_y == 433u,
                  "Defect 6 / W23A C0: LCD Focus Rack HUD pill sits at y=410..433 (0 px overlap with y=438..479!)");
        }
        memset(g_fb16[0], 0, 1024u * 768u * sizeof(u16));
        xpan_paint_hud_pill_on_offbitmap(g_fb16[0], 1024u, 768u, 1024u, 1u, "[A SET] SET B", XPAN_ACCENT_GOLD, 0xFFFFFFFFu);
        {
            u32 bot_hit = 0u, min_y = 768u, max_y = 0u;
            for (u32 y = 0u; y < 768u; y++) {
                for (u32 x = 0u; x < 1024u; x++) {
                    if (g_fb16[0][y * 1024u + x] != 0u) {
                        if (y < min_y) min_y = y;
                        if (y > max_y) max_y = y;
                        if (y >= 700u) bot_hit++;
                    }
                }
            }
            CHECK(bot_hit == 0u && min_y == 644u && max_y == 691u,
                  "Defect 6 / W23A C0: EVF Focus Rack HUD pill sits at y=644..691 (0 px overlap with y=700..767!)");
        }

        /* 13f. Fix #337/#344: Lock-free ghost_seq seqlock reader + legacy fallback */
        {
            static u32 mock_sfx_dw[1024];
            static u8  out_y[64u * 48u];
            u32 seq = 99u;
            memset(mock_sfx_dw, 0, sizeof(mock_sfx_dw));
            mock_sfx_dw[96] = 0x54534847u; /* 'GHST' */
            mock_sfx_dw[97] = 1u;          /* ghost_ready */
            memset((u8 *)(mock_sfx_dw + 100), 0xA5, 64u * 48u);

            /* (1) Active Wave 19 seqlock write (hook_lock=1, odd ghost_seq=1) -> MUST return 0 (no torn read!) */
            mock_sfx_dw[24] = 1u; /* hook_lock = 1 */
            mock_sfx_dw[98] = 1u; /* odd */
            CHECK(xpan_read_ghost_seqlock(mock_sfx_dw, out_y, &seq) == 0,
                  "Seqlock: active Wave 19 odd write with hook_lock=1 skipped cleanly (0 torn frames!)");

            /* (2) Stable Wave 19 seqlock (hook_lock=0, even ghost_seq=2) -> returns 1 with exact 3072 B copy! */
            mock_sfx_dw[24] = 0u;
            mock_sfx_dw[98] = 2u;
            memset(out_y, 0, sizeof(out_y));
            CHECK(xpan_read_ghost_seqlock(mock_sfx_dw, out_y, &seq) == 1 && seq == 2u &&
                  out_y[0] == 0xA5u && out_y[3071] == 0xA5u,
                  "Seqlock: stable Wave 19 even seq=2 copies all 3,072 B cleanly");

            /* (3) Legacy GHST with ghost_seq==0 -> graceful fallback! */
            mock_sfx_dw[98] = 0u;
            memset(out_y, 0, sizeof(out_y));
            CHECK(xpan_read_ghost_seqlock(mock_sfx_dw, out_y, &seq) == 1 && seq == 0u &&
                  out_y[0] == 0xA5u && out_y[3071] == 0xA5u,
                  "Seqlock: legacy GHST with ghost_seq==0 falls back cleanly");

            /* (4) Legacy Wave 18 odd-resting (ghost_seq==1, hook_lock==0) -> compatible! */
            mock_sfx_dw[24] = 0u;
            mock_sfx_dw[98] = 1u;
            memset(out_y, 0, sizeof(out_y));
            CHECK(xpan_read_ghost_seqlock(mock_sfx_dw, out_y, &seq) == 1 && seq == 1u &&
                  out_y[0] == 0xA5u,
                  "Seqlock: legacy Wave 18 odd-resting seq=1 (hook_lock=0) stays compatible");

            /* (5) ghost_ready==0 -> returns 0 */
            mock_sfx_dw[97] = 0u;
            CHECK(xpan_read_ghost_seqlock(mock_sfx_dw, out_y, &seq) == 0,
                  "Seqlock: ghost_ready==0 returns 0");
        }

        /* 13g. Upgrade: Live ARRI/RED Optical DoF + Thermal degC + Battery V Strip inside Micro-Status Pill */
        {
            /* Wave 19d real-silicon Ver. 2.01 unit scaling checks (IMG_4016.jpeg: 24mm F1.4 -> raw 240 & 140!) */
            u32 nf_mm = 0u; u16 na_x10 = 0u;
            xpan_normalize_raw_telem(240u, 140u, 0u, 0u, &nf_mm, &na_x10);
            CHECK(nf_mm == 24u && na_x10 == 14u,
                  "Ver. 2.01 Unit Fix (IMG_4016): raw focal=240 (0.1mm) & fno=140 (f*100) -> 24mm F1.4");
            xpan_normalize_raw_telem(350u, 140u, 0u, 0u, &nf_mm, &na_x10);
            CHECK(nf_mm == 35u && na_x10 == 14u,
                  "Ver. 2.01 Unit Fix: raw focal=350 & fno=140 -> 35mm F1.4");
            xpan_normalize_raw_telem(500u, 280u, 0u, 0u, &nf_mm, &na_x10);
            CHECK(nf_mm == 50u && na_x10 == 28u,
                  "Ver. 2.01 Unit Fix: raw focal=500 & fno=280 -> 50mm F2.8");
            xpan_normalize_raw_telem(2000u, 1100u, 0u, 0u, &nf_mm, &na_x10);
            CHECK(nf_mm == 200u && na_x10 == 110u,
                  "Ver. 2.01 Unit Fix: raw focal=2000 & fno=1100 -> 200mm F11.0");
            xpan_normalize_raw_telem(6000u, 6400u, 0u, 0u, &nf_mm, &na_x10);
            CHECK(nf_mm == 600u && na_x10 == 640u,
                  "Ver. 2.01 Unit Fix: raw focal=6000 & fno=6400 -> 600mm F64.0");
            xpan_normalize_raw_telem(0u, 0u, 0u, 0u, &nf_mm, &na_x10);
            CHECK(nf_mm == 0u && na_x10 == 0u,
                  "Ver. 2.01 Unit Fix: zero BSS stays silent (0, 0)");
            xpan_normalize_raw_telem(0xFFFFFFFFu, 0u, 140u, 100u, &nf_mm, &na_x10);
            CHECK(nf_mm == 0u && na_x10 == 14u,
                  "Ver. 2.01 Unit Fix: detached focal (-1) -> 0; cine_iris rational 140/100 -> F1.4");
            xpan_normalize_raw_telem(350u, 0u, 28u, 10u, &nf_mm, &na_x10);
            CHECK(nf_mm == 35u && na_x10 == 28u,
                  "Ver. 2.01 Unit Fix: cine_iris rational 28/10 -> F2.8");
            xpan_normalize_raw_telem(39u, 49u, 140u, 0u, &nf_mm, &na_x10);
            CHECK(nf_mm == 0u && na_x10 == 0u,
                  "Ver. 2.01 Unit Fix: out-of-range raw (<40 / <50) & cine_den==0 safely rejected");

            u32 h_mm = 0u, near_mm = 0u, far_mm = 0u;
            /* End-to-end IMG_4016 24mm F1.4 FF @ INF: normalized raw(240,140) -> H=13738mm (13.7m, NOT 137m!) */
            xpan_normalize_raw_telem(240u, 140u, 0u, 0u, &nf_mm, &na_x10);
            CHECK(xpan_calc_dof_mm(nf_mm, na_x10, XPAN_DIST_INF_MM, 30u, &h_mm, &near_mm, &far_mm) == 1 &&
                  h_mm >= 13737u && h_mm <= 13739u && far_mm == XPAN_DIST_INF_MM,
                  "Cinema Pro DoF (IMG_4016): normalized 24mm F1.4 FF hyperfocal H=13.7m (exact, not 10x!)");
            /* 35mm f/1.4 @ 2.0m FF (CoC=30um): H=29202mm, near=1874mm, far=2144mm */
            CHECK(xpan_calc_dof_mm(35u, 14u, 2000u, 30u, &h_mm, &near_mm, &far_mm) == 1 &&
                  h_mm >= 29200u && h_mm <= 29205u && near_mm >= 1873u && near_mm <= 1875u &&
                  far_mm >= 2143u && far_mm <= 2145u,
                  "Cinema Pro DoF: 35mm f/1.4 @ 2.0m FF matches exact optical formula (<=1mm)");
            /* 50mm f/2.0 @ 3.0m APS-C (CoC=19um): H=65839mm, near=2871mm, far=3141mm */
            CHECK(xpan_calc_dof_mm(50u, 20u, 3000u, 19u, &h_mm, &near_mm, &far_mm) == 1 &&
                  h_mm >= 65837u && h_mm <= 65842u && near_mm >= 2870u && near_mm <= 2873u &&
                  far_mm >= 3139u && far_mm <= 3143u,
                  "Cinema Pro DoF: 50mm f/2.0 @ 3.0m APS-C matches exact optical formula (<=1mm)");
            /* 24mm f/8.0 @ 5.0m FF (hyperfocal H=2424mm -> near=1627mm, far==INF!) */
            CHECK(xpan_calc_dof_mm(24u, 80u, 5000u, 30u, &h_mm, &near_mm, &far_mm) == 1 &&
                  h_mm == 2424u && near_mm >= 1626u && near_mm <= 1628u &&
                  far_mm == XPAN_DIST_INF_MM,
                  "Cinema Pro DoF: 24mm f/8.0 @ 5.0m FF detects hyperfocal (far==INF)");

            /* Pill formatting checks */
            char pbuf[72];
            u32 pacc = 0u;
            struct xpan_cinema_telem tm;
            memset(&tm, 0, sizeof(tm));
            /* All zeros (QEMU default .bss!) -> 0 chars emitted when all mods off! */
            CHECK(xpan_build_status_pill(3u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, &tm, pbuf, &pacc) == 0u &&
                  pbuf[0] == '\0',
                  "Cinema Pro Pill: zero-initialized QEMU .bss emits 0 chars (0 residual px!)");

            /* Full ARRI/RED optics + DoF + thermal + battery combined with OG 5.7K + WF */
            tm.focal_mm = 35u; tm.aperture_x10 = 14u; tm.apsc_mode = 0u; tm.focus_dist_mm = 2000u;
            tm.imager_temp_c = 42; tm.board_temp_c = 39; tm.batt_mv = 7820u;
            CHECK(xpan_build_status_pill(3u, 0u, 2u, 0u, 0u, 0u, 0u, 0u, 1u, &tm, pbuf, &pacc) != 0u &&
                  strcmp(pbuf, "OG 5.7K \xC2\xB7 WF \xC2\xB7 35MM F1.4 2.0M[1.9-2.1] \xC2\xB7 42C 7.8V") == 0 &&
                  pacc == XPAN_ACCENT_CYAN,
                  "Cinema Pro Pill: exact combined OG 5.7K * WF * 35MM F1.4 2.0M[1.9-2.1] * 42C 7.8V");

            /* Lens without distance (focus_dist_mm==0) omits DoF cleanly */
            tm.focal_mm = 50u; tm.aperture_x10 = 28u; tm.focus_dist_mm = 0u;
            tm.imager_temp_c = 38; tm.board_temp_c = 0; tm.batt_mv = 8100u;
            CHECK(xpan_build_status_pill(2u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, &tm, pbuf, &pacc) != 0u &&
                  strcmp(pbuf, "50MM F2.8 \xC2\xB7 38C 8.1V") == 0,
                  "Cinema Pro Pill: lens without focus distance shows clean 50MM F2.8 * 38C 8.1V");

            /* Infinity focus shows INF[H:29M] */
            tm.focal_mm = 35u; tm.aperture_x10 = 14u; tm.focus_dist_mm = XPAN_DIST_INF_MM;
            tm.imager_temp_c = 0; tm.board_temp_c = 0; tm.batt_mv = 0u;
            CHECK(xpan_build_status_pill(3u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, &tm, pbuf, &pacc) != 0u &&
                  strcmp(pbuf, "35MM F1.4 INF[H:29M]") == 0,
                  "Cinema Pro Pill: infinity focus formats 35MM F1.4 INF[H:29M]");

            /* Thermal >= 63C or battery < 6.8V escalates pill accent to XPAN_ACCENT_WARN */
            tm.imager_temp_c = 65; tm.batt_mv = 7400u;
            CHECK(xpan_build_status_pill(3u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, &tm, pbuf, &pacc) != 0u &&
                  pacc == XPAN_ACCENT_WARN,
                  "Cinema Pro Pill: thermal >= 63C escalates accent to WARN");
            tm.imager_temp_c = 40; tm.batt_mv = 6700u;
            CHECK(xpan_build_status_pill(3u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, &tm, pbuf, &pacc) != 0u &&
                  pacc == XPAN_ACCENT_WARN,
                  "Cinema Pro Pill: battery < 6.8V escalates accent to WARN");

            /* Astro Night Red (scope_mode==10) suppresses Cinema Pro Pill completely (0 px!) */
            CHECK(xpan_build_status_pill(3u, 0u, 2u, 0u, 0u, 0u, 0u, 0u, 10u, &tm, pbuf, &pacc) == 0u &&
                  pbuf[0] == '\0',
                  "Cinema Pro Pill: Astro Night Red suppresses all telemetry cleanly (0 scotopic glare!)");

            /* Wave 23A Pure-Stock Zero-Clutter check: default HUD=Active Mods (0) + all mods OFF + optics -> 0 px! */
            g_host_data.toast_active = 0u; g_host_data.toast_pending = 0u;
            g_host_data.hud_mode = XPAN_HUD_ACTIVE_MODS;
            g_sysmode = 3u; g_active_sid = 0u; g_fb_w = 640u; g_fb_h = 480u; g_fb_rowpx = 640u; g_fb_fmt = 1u;
            g_mock_telem.focal_mm = 35u; g_mock_telem.aperture_x10 = 14u; g_mock_telem.focus_dist_mm = 2000u;
            g_mock_telem.imager_temp_c = 42; g_mock_telem.board_temp_c = 40; g_mock_telem.batt_mv = 7820u;
            g_mock_telem.disp_mode = 0u;
            memset(g_fb16[0], 0, 640u * 480u * sizeof(u16));
            (void)xpan_hook_draw_fb(fake_gfxeng);
            CHECK(g_host_data.had_status_pill == 0u && g_fb16[0][57u * 640u + 320u] == 0x0000u,
                  "Wave 23A Pure-Stock Zero-Clutter: HUD=Active Mods + 0 active overrides emits 0 px even with live optics!");

            /* Live render via xpan_hook_draw_fb in HUD=Mods+Optics (1): strictly y >= 52 (0 px in y=0..51!) */
            g_host_data.hud_mode = XPAN_HUD_MODS_OPTICS;
            memset(g_fb16[0], 0, 640u * 480u * sizeof(u16));
            CHECK(xpan_hook_draw_fb(fake_gfxeng) == 1u && g_host_data.had_status_pill == 1u,
                  "Cinema Pro Pill renders live via xpan_hook_draw_fb in HUD=Mods+Optics");
            u32 top52_hit = 0u, pill_hit = 0u;
            for (u32 y = 0u; y < 480u; y++) {
                for (u32 x = 0u; x < 640u; x++) {
                    if ((y == 16u && (x == 50u || x == 51u)) || (y == 460u && x == 100u)) continue;
                    if (g_fb16[0][y * 640u + x] != 0u) {
                        if (y < 52u) top52_hit++;
                        if (y >= 52u && y <= 64u) pill_hit++;
                    }
                }
            }
            CHECK(top52_hit == 0u && pill_hit > 500u,
                  "Cinema Pro Pill strictly obeys y >= 52 (0 px in Sony top bar y=0..51!)");
            g_host_data.hud_mode = XPAN_HUD_ACTIVE_MODS;

            /* 13h. #355/#356 Cross-Mod Hygiene: Focus Rack bottom HUD suppressed on Astro Night Red & idle DISP=NO_INFO */
            memset(&g_mock_telem, 0, sizeof(g_mock_telem));
            g_mock_telem.imager_temp_c = XPAN_TEMP_INVALID; g_mock_telem.board_temp_c = XPAN_TEMP_INVALID;
            g_fcrk_hud.active = 1; g_fcrk_hud.accent = XPAN_ACCENT_CYAN; g_fcrk_hud.prog_pct = 0xFFFFFFFFu;
            g_fcrk_hud.seq = 10u; strcpy(g_fcrk_hud.text, "[A+B READY] TAP=RACK");
            g_scope_mock_present = 1; g_scope_mock_mode = 10u; g_scope_mock_commits = 99u;
            g_host_data.watch_scope_mode = 10u; g_host_data.watch_scope_commits = 99u;
            g_host_data.toast_active = 0u; g_host_data.toast_pending = 0u;
            g_active_sid = 0u; g_fb_idx = 0u;
            memset(g_fb16[0], 0, 640u * 480u * sizeof(u16));
            (void)xpan_hook_draw_fb(fake_gfxeng);
            CHECK(g_host_data.had_fcrk_hud == 0u && g_fb16[0][425u * 640u + 320u] == 0x0000u,
                  "#355/#356: Astro Night Red suppresses idle Focus Rack bottom HUD pill (0 scotopic glare!)");
            g_fcrk_hud.prog_pct = 50u;
            memset(g_fb16[0], 0, 640u * 480u * sizeof(u16));
            (void)xpan_hook_draw_fb(fake_gfxeng);
            CHECK(g_host_data.had_fcrk_hud == 0u && g_fb16[0][425u * 640u + 320u] == 0x0000u,
                  "#355/#356: Astro Night Red suppresses live racking Focus Rack HUD pill too (0 non-red px!)");
            /* Wave 33.2 Default-ON: DISP=NO_INFO (sid=9) shows enabled Focus Rack pill immediately;
             * explicit swipe_clean_mute==1 hides idle pill (prog>100) while preserving active racking (prog<=100)! */
            g_scope_mock_mode = 0u; g_host_data.watch_scope_mode = 0u;
            g_active_sid = 9u; g_fcrk_hud.prog_pct = 0xFFFFFFFFu;
            g_host_data.swipe_clean_mute = 0u;
            memset(g_fb16[0], 0, 640u * 480u * sizeof(u16));
            CHECK(xpan_hook_draw_fb(fake_gfxeng) == 1u && g_host_data.had_fcrk_hud == 1u &&
                  g_fb16[0][425u * 640u + 320u] != 0x0000u,
                  "W33.2 Default-ON: DISP=NO_INFO (sid=9) shows armed Focus Rack pill by default!");
            g_host_data.swipe_clean_mute = 1u;
            memset(g_fb16[0], 0, 640u * 480u * sizeof(u16));
            (void)xpan_hook_draw_fb(fake_gfxeng);
            CHECK(g_host_data.had_fcrk_hud == 0u && g_fb16[0][425u * 640u + 320u] == 0x0000u,
                  "W33.2 Swipe Clean View: swipe_clean_mute==1 suppresses idle lv_armed Focus Rack pill (0 px!)");
            g_fcrk_hud.prog_pct = 50u;
            memset(g_fb16[0], 0, 640u * 480u * sizeof(u16));
            CHECK(xpan_hook_draw_fb(fake_gfxeng) == 1u && g_host_data.had_fcrk_hud == 1u &&
                  g_fb16[0][425u * 640u + 320u] != 0x0000u,
                  "W33.2 Swipe Clean View: preserves live Focus Rack progress pill while actively racking (prog<=100)");
            g_host_data.swipe_clean_mute = 0u;
            g_fcrk_hud.active = 0; g_scope_mock_present = 0; g_active_sid = 0u;
        }

        /* =====================================================================
         * 14. Wave 23A "Never Lost" UX Suite Tests
         * ===================================================================== */
        {
            /* 14a. +14 Font Glyphs & UTF-8 decoder */
            const char *new_ascii = "()<!|,?_~";
            for (u32 i = 0u; new_ascii[i]; i++) {
                u32 gi = xpan_glyph_idx(new_ascii[i]);
                CHECK(gi >= 50u && gi < 64u, "W23A font: every new punctuation char maps to 50..63");
                u8 any = 0u;
                for (u32 r = 0u; r < 7u; r++) any |= XPAN_FONT_5X7[gi][r];
                CHECK(any != 0u, "W23A font: new punctuation glyph bitmap non-empty");
            }
            const char *u8_str = "RACK \xC2\xB7 A (1.2M) \xE2\x86\x94 B (3.8M) \xE2\x80\x94 42\xC2\xB0""C \xE2\x94\x81\xE2\x97\x8F";
            u32 gpos = 0u, gcnt = 0u, saw_dot = 0u, saw_arr = 0u, saw_dash = 0u, saw_deg = 0u, saw_bar = 0u, saw_bead = 0u;
            for (;;) {
                u32 g = xpan_next_glyph(u8_str, &gpos);
                if (g == 0xFFFFFFFFu) break;
                gcnt++;
                if (g == 43u) saw_dot  = 1u;
                if (g == 60u) saw_arr  = 1u;
                if (g == 63u) saw_dash = 1u;
                if (g == 59u) saw_deg  = 1u;
                if (g == 62u) saw_bar  = 1u;
                if (g == 61u) saw_bead = 1u;
            }
            CHECK(saw_dot && saw_arr && saw_dash && saw_deg && saw_bar && saw_bead && gcnt == 36u,
                  "W23A font: UTF-8 decoder resolves middle-dot, <->, em-dash, degree, bar, bullet cleanly");

            /* 14b. UXMB v1 4-slot CAS ring bus, 47-char copy & P0 WARN > P1 ACTION > P2 INFO preemption */
            memset(&g_host_data.ux_bus, 0, sizeof(g_host_data.ux_bus));
            g_host_data.toast_active = 0u; g_host_data.toast_pending = 0u; g_host_data.active_toast_prio = UX_PRIO_INFO;
            CHECK(ux_post_toast_bus(&g_host_data.ux_bus, UX_SRC_FF60, UX_PRIO_ACTION, UX_ACCENT_CYAN,
                                    1500u, UX_TF_REPLACE_SRC | UX_TF_SHOW_PROG,
                                    "FF 4K 60P * 3:2 OPEN GATE (3840x2560)") == 1,
                  "W23A UXMB: publish 37-char FF 4K 60p toast succeeds");
            CHECK(ux_post_toast_bus(&g_host_data.ux_bus, UX_SRC_PSHIFT, UX_PRIO_ACTION, UX_ACCENT_CYAN,
                                    1800u, UX_TF_REPLACE_SRC | UX_TF_SHOW_PROG,
                                    "PIXEL SHIFT * 16-SHOT (0 NVRAM SAFE)") == 1,
                  "W23A UXMB: publish 36-char Pixel Shift toast succeeds");
            CHECK(xpan_poll_uxmb_bus(&g_host_data) == 1 &&
                  strcmp((const char *)g_host_data.active_toast_text, "PIXEL SHIFT * 16-SHOT (0 NVRAM SAFE)") == 0,
                  "W23A UXMB: consumer drains newest equal-priority ACTION toast (full >35 char fidelity!)");
            /* Now publish P0 WARN + P2 INFO together -> P0 WARN must win! */
            CHECK(ux_post_toast_bus(&g_host_data.ux_bus, UX_SRC_WAKEHEAL, UX_PRIO_WARN, UX_ACCENT_GOLD,
                                    3000u, UX_TF_REPLACE_SRC, "CP WOKE * SWITCH STILLS TO HEAL") == 1,
                  "W23A UXMB: publish P0 WARN");
            CHECK(ux_post_toast_bus(&g_host_data.ux_bus, UX_SRC_HUD, UX_PRIO_INFO, UX_ACCENT_CYAN,
                                    1500u, 0u, "LOW PRIO INFO") == 1,
                  "W23A UXMB: publish P2 INFO");
            CHECK(xpan_poll_uxmb_bus(&g_host_data) == 1 &&
                  g_host_data.active_toast_prio == UX_PRIO_WARN &&
                  strcmp((const char *)g_host_data.active_toast_text, "CP WOKE * SWITCH STILLS TO HEAL") == 0,
                  "W23A UXMB: P0 WARN preempts P2 INFO deterministically");
            /* Subsequent P2 INFO cannot clobber pending P0 WARN */
            xpan_queue_toast_prio(&g_host_data, "SHOULD NOT CLOBBER WARN", UX_ACCENT_CYAN, 1500u, UX_PRIO_INFO);
            CHECK(strcmp((const char *)g_host_data.active_toast_text, "CP WOKE * SWITCH STILLS TO HEAL") == 0,
                  "W23A UXMB: P2 INFO cannot overwrite pending P0 WARN");
            g_host_data.toast_active = 0u; g_host_data.toast_pending = 0u; g_host_data.active_toast_prio = UX_PRIO_INFO;

            /* 14c. Active Mods Pill v2: FF60 aspects, MLUT, Pixel Shift, Wake-Heal Pending, Film Roll ST standby */
            char p2[72]; u32 a2 = 0u;
            struct xpan_cinema_telem tm2; memset(&tm2, 0, sizeof(tm2));
            tm2.focal_mm = 35u; tm2.aperture_x10 = 14u; tm2.imager_temp_c = 42; tm2.batt_mv = 7800u;
            CHECK(xpan_build_status_pill_v2(3u, XPAN_HUD_ACTIVE_MODS, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u,
                                            0u, 0u, 0u, &tm2, p2, &a2) == 0u,
                  "W23A Pill v2: Active Mods + 0 mods + normal optics/42C/7.8V -> 0 chars (Pure Stock!)");
            CHECK(xpan_build_status_pill_v2(3u, XPAN_HUD_ACTIVE_MODS, 0u, 2u, 2u, 2u, 2u, 5u, 0u, 4u, 0u, 0u,
                                            0u, 0u, 0u, &tm2, p2, &a2) != 0u &&
                  strstr(p2, "OG 5.7K") != NULL && strstr(p2, "FF60 3:2") != NULL &&
                  strstr(p2, "1.5X") != NULL && strstr(p2, "2383") != NULL && strstr(p2, "GOLD200") != NULL,
                  "W23A Pill v2: Movie stack shows OG 5.7K + FF60 3:2 + 1.5X + 2383 + GOLD200");
            /* Film Roll armed on stock ST (cl_val=0) shows explicit KODAK(ST) hint! */
            CHECK(xpan_build_status_pill_v2(2u, XPAN_HUD_ACTIVE_MODS, 1u, 0u, 0u, 0u, 2u, 0u, 0u, 0u, 2u, 1u,
                                            0u, 0u, 0u, &tm2, p2, &a2) != 0u &&
                  strstr(p2, "HEAL->STILLS") != NULL && strstr(p2, "XPAN") != NULL &&
                  strstr(p2, "PS16") != NULL && strstr(p2, "KODAK(ST)") != NULL,
                  "W23A Pill v2: Stills stack shows HEAL->STILLS + XPAN + PS16 + KODAK(ST) standby hint");
            /* Toasts Only & Off suppress Zone A pill completely */
            CHECK(xpan_build_status_pill_v2(3u, XPAN_HUD_TOASTS_ONLY, 0u, 2u, 2u, 2u, 2u, 5u, 0u, 4u, 0u, 1u,
                                            0u, 0u, 0u, &tm2, p2, &a2) == 0u,
                  "W23A Pill v2: HUD=Toasts Only suppresses Zone A pill");
            CHECK(xpan_build_status_pill_v2(3u, XPAN_HUD_OFF, 0u, 2u, 2u, 2u, 2u, 5u, 0u, 4u, 0u, 1u,
                                            0u, 0u, 0u, &tm2, p2, &a2) == 0u,
                  "W23A Pill v2: HUD=Off suppresses Zone A pill");

            /* 14d. Dynamic 4-Dock Zone C0..C3 Focus Rack + Visual Track (0 px Scope & Legend Overlap LCD & EVF!) */
            u32 cx0 = 0u, cy0 = 0u, cw = 0u, ch = 0u;
            xpan_compute_focus_rack_zone(640u, 480u, 0u, 0, &cx0, &cy0, &cw, &ch);
            CHECK(cx0 == 160u && cy0 == 410u && cw == 320u && ch == 24u, "W23A Zone C0 LCD exact rect");
            xpan_compute_focus_rack_zone(640u, 480u, 1u, 0, &cx0, &cy0, &cw, &ch);
            CHECK(cx0 == 112u && cy0 == 410u && cw == 256u && ch == 24u && cx0 + cw - 1u < 376u && cx0 > 104u,
                  "W23A Zone C1 LCD clears Audio (<=104) and Compact Scope (>=376)!");
            xpan_compute_focus_rack_zone(640u, 480u, 9u, 0, &cx0, &cy0, &cw, &ch);
            CHECK(cx0 == 160u && cy0 == 384u && cw == 320u && ch == 24u && cy0 + ch - 1u < 414u,
                  "W23A Zone C2 LCD clears 16:9/3:2 ELZ Legend (>=414)!");
            xpan_compute_focus_rack_zone(640u, 480u, 9u, 1, &cx0, &cy0, &cw, &ch);
            CHECK(cx0 == 160u && cy0 == 364u && cw == 320u && ch == 24u && cy0 > 359u && cy0 + ch - 1u < 394u,
                  "W23A Zone C3 LCD clears AF (<=359) and 2.4:1 Legend (>=394)!");
            xpan_compute_focus_rack_zone(1024u, 768u, 9u, 1, &cx0, &cy0, &cw, &ch);
            CHECK(cx0 == 256u && cy0 == 578u && cw == 512u && ch == 48u && cy0 > 575u && cy0 + ch - 1u < 630u,
                  "W23A Zone C3 EVF clears EVF AF (<=575) and 2.4:1 Legend (>=630)!");
            /* Render active A:1.2M|B:3.8M|2.5S visual progress track in Zone C1 (w/ Compact Scope) -> 0 px in x>=376! */
            memset(g_fb16[0], 0, 640u * 480u * sizeof(u16));
            xpan_paint_focus_rack_zone_c(g_fb16[0], 640u, 480u, 640u, 1u, "A:1.2M|B:3.8M|2.5S",
                                         XPAN_ACCENT_CYAN, 62u, 1u, 0);
            u32 c1_inside = 0u, c1_leak = 0u;
            for (u32 y = 0u; y < 480u; y++) {
                for (u32 x = 0u; x < 640u; x++) {
                    if (g_fb16[0][y * 640u + x] != 0u) {
                        if (x >= 112u && x <= 367u && y >= 410u && y <= 433u) c1_inside++;
                        else c1_leak++;
                    }
                }
            }
            CHECK(c1_inside > 4000u && c1_leak == 0u,
                  "W23A Zone C1 visual A ━━━●━━ B track stays 100% inside [112..367, 410..433] (0 px scope/audio/bar leak!)");

            /* 14e. Cinema HUD Leaf (hud_avail/cond/get/set/commit) + Zone D3 Focus Tape (Full Pro HUD) */
            CHECK(hud_avail() == 0u && hud_cond() == 1u && hud_get() == XPAN_HUD_ACTIVE_MODS,
                  "W23A Cinema HUD leaf defaults to Active Mods (0) and is always enabled");
            hud_set(XPAN_HUD_FULL_PRO);
            CHECK(hud_get() == XPAN_HUD_FULL_PRO, "W23A Cinema HUD staged preview works");
            CHECK(hud_commit(HUD_ALIASES[XPAN_HUD_FULL_PRO]) == 1u &&
                  g_host_data.hud_mode == XPAN_HUD_FULL_PRO && g_host_data.hud_staged == 0u &&
                  strcmp((const char *)g_host_data.active_toast_text, "HUD \xC2\xB7 FULL PRO HUD") == 0,
                  "W23A Cinema HUD commit updates hud_mode=2 and posts confirmation toast");
            /* Render Zone D3 Focus Tape via xpan_hook_draw_fb -> strictly inside [56..583, 82..117]! */
            g_host_data.toast_active = 0u; g_host_data.toast_pending = 0u;
            g_sysmode = 3u; g_active_sid = 0u; g_fb_w = 640u; g_fb_h = 480u; g_fb_rowpx = 640u; g_fb_fmt = 1u;
            g_mock_telem.focal_mm = 35u; g_mock_telem.aperture_x10 = 14u; g_mock_telem.focus_dist_mm = 2400u;
            g_mock_telem.imager_temp_c = 42; g_mock_telem.board_temp_c = 40; g_mock_telem.batt_mv = 7820u;
            g_mock_telem.disp_mode = 0u;
            memset(g_fb16[0], 0, 640u * 480u * sizeof(u16));
            CHECK(xpan_hook_draw_fb(fake_gfxeng) == 1u && g_host_data.had_telem_pro == 1u,
                  "W23A Full Pro HUD renders Zone D3 Focus Tape live");
            u32 d3_inside = 0u, af_leak = 0u;
            for (u32 y = 80u; y < 360u; y++) {
                for (u32 x = 0u; x < 640u; x++) {
                    if (g_fb16[0][y * 640u + x] != 0u) {
                        if (x >= 56u && x <= 583u && y >= 82u && y <= 117u) d3_inside++;
                        else af_leak++;
                    }
                }
            }
            CHECK(d3_inside > 10000u && af_leak == 0u,
                  "W23A Zone D3 Focus Tape stays 100% inside [56..583, 82..117] (0 px in Zone B <=79, touch strips, or AF >=120!)");
            /* Clean reset */
            CHECK(hud_commit(HUD_ALIASES[XPAN_HUD_ACTIVE_MODS]) == 1u && g_host_data.hud_mode == XPAN_HUD_ACTIVE_MODS,
                  "W23A Cinema HUD commit cleanly restores Active Mods (0)");
            memset(&g_mock_telem, 0, sizeof(g_mock_telem));
            g_mock_telem.imager_temp_c = XPAN_TEMP_INVALID; g_mock_telem.board_temp_c = XPAN_TEMP_INVALID;

            /* 15. WAVE 24 FRONTIER CINEMA HUD VERIFICATION:
             *     (a) Feature 3: On-Camera Live Proxy-OFF Warning (Movie + Proxy==ON + 120p/FF60 3:2)
             *     (b) Feature 1: Zone D3 Hyperfocal Lock & Live Near/Far DoF auto-surface
             *     (c) Feature 2: Zone A + Zone D3 Live Auto-ETTR clip-margin readout
             *     (d) Feature 4: Digital TC Slate 1-frame optical clapboard card dispatch (0 B cave!) */
            {
                /* 15a. Proxy-OFF Warning: edge-triggered UXMB P0 WARN toast + Zone A PRX! pill that clears instantly */
                g_sysmode = 3u; g_active_sid = 0u; g_ff60p_mock_mode = 2u; /* FF60 3:2 2CORE */
                g_mock_proxy_rec_on = 1u; g_mock_movie_120p = 0u;
                g_host_data.toast_active = 0u; g_host_data.toast_pending = 0u;
                g_host_data.watch_proxy_warn = 0u; g_host_data.active_toast_prio = UX_PRIO_INFO;
                u32 trig0 = g_host_data.toast_triggers;
                CHECK(xpan_hook_draw_fb(fake_gfxeng) == 1u && g_host_data.watch_proxy_warn == 1u &&
                      g_host_data.proxy_pill_on == 1u && g_host_data.toast_triggers == trig0 + 1u &&
                      g_host_data.active_toast_prio == UX_PRIO_WARN &&
                      strstr((const char *)g_host_data.active_toast_text, "PROXY REC ON") != NULL &&
                      strstr((const char *)g_host_data.active_toast_text, "120P") != NULL,
                      "W24 Proxy Warning: Movie + FF60 3:2 + Proxy==ON fires edge-triggered P0 WARN toast!");
                /* Second frame while still ON -> does NOT re-trigger toast (no spam!) */
                u32 trig1 = g_host_data.toast_triggers;
                CHECK(xpan_hook_draw_fb(fake_gfxeng) == 1u && g_host_data.toast_triggers == trig1,
                      "W24 Proxy Warning: steady Proxy==ON never spams toast");
                /* Zone A Pill v3 shows amber PRX! when toast finishes */
                char p3[72]; u32 a3 = 0u;
                CHECK(xpan_build_status_pill_v3(3u, XPAN_HUD_ACTIVE_MODS, 0u, 0u, 2u, 0u, 0u, 0u, 0u, 0u, 0u, 0u,
                                                0u, 0u, 0u, 1u, NULL, NULL, NULL, p3, &a3) != 0u &&
                      strstr(p3, "PRX!") != NULL && a3 == XPAN_ACCENT_GOLD,
                      "W24 Proxy Warning: Zone A pill shows amber PRX!");
                /* Toggle Proxy OFF -> clears PRX! pill and resets edge latch immediately! */
                g_mock_proxy_rec_on = 0u;
                g_host_data.toast_active = 0u; g_host_data.toast_pending = 0u;
                CHECK(xpan_hook_draw_fb(fake_gfxeng) == 1u && g_host_data.watch_proxy_warn == 0u &&
                      g_host_data.proxy_pill_on == 0u,
                      "W24 Proxy Warning: turning Proxy OFF clears PRX! instantly and resets latch!");
                /* Re-trigger via 120p Movie mode (with ff60==0) -> fires again cleanly! */
                g_ff60p_mock_mode = 0u; g_mock_movie_120p = 1u; g_mock_proxy_rec_on = 1u;
                u32 trig2 = g_host_data.toast_triggers;
                CHECK(xpan_hook_draw_fb(fake_gfxeng) == 1u && g_host_data.toast_triggers == trig2 + 1u &&
                      g_host_data.proxy_pill_on == 1u,
                      "W24 Proxy Warning: 120p Movie + Proxy==ON triggers warning even with ff60==0!");
                /* Stills mode suppresses Proxy warning */
                g_sysmode = 2u;
                CHECK(xpan_hook_draw_fb(fake_gfxeng) == 1u && g_host_data.proxy_pill_on == 0u &&
                      g_host_data.watch_proxy_warn == 0u,
                      "W24 Proxy Warning: suppressed cleanly in Stills mode");
                /* Wave 32.1: When proxy_autogate_c2_v1 is active, calm PRX AUTO replaces amber PRX! warning */
                g_sysmode = 3u; g_mock_proxy_rec_on = 1u; g_mock_movie_120p = 1u; g_mock_proxy_autogate = 1u;
                g_host_data.watch_proxy_warn = 0u; g_host_data.active_toast_prio = UX_PRIO_INFO;
                g_host_data.toast_active = 0u; g_host_data.toast_pending = 0u;
                CHECK(xpan_hook_draw_fb(fake_gfxeng) == 1u && g_host_data.proxy_pill_on == 2u &&
                      g_host_data.watch_proxy_warn == 2u &&
                      strstr((const char *)g_host_data.active_toast_text, "PROXY AUTO-MUTED") != NULL,
                      "W32.1 Proxy Auto-Gate: calm P1 INFO toast instead of amber crash warning!");
                { char pa[72]; u32 aa = 99u;
                  CHECK(xpan_build_status_pill_v3(3u, XPAN_HUD_ACTIVE_MODS, 0u, 0u, 1u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 2u, NULL, NULL, NULL, pa, &aa) > 0u &&
                        strstr(pa, "PRX AUTO") != NULL && strstr(pa, "PRX!") == NULL && aa == XPAN_ACCENT_TEAL,
                        "W32.1 Proxy Auto-Gate: Zone A pill shows calm teal PRX AUTO (no PRX!)");
                  CHECK(xpan_build_status_pill_v3(3u, XPAN_HUD_OFF, 0u, 0u, 1u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 2u, NULL, NULL, NULL, pa, &aa) == 0u,
                        "W32.1 Proxy Auto-Gate: Clean-View suppresses calm PRX AUTO cleanly");
                }
                g_mock_proxy_autogate = 0u; g_mock_proxy_rec_on = 0u; g_mock_movie_120p = 0u; g_sysmode = 3u;
                g_host_data.toast_active = 0u; g_host_data.toast_pending = 0u; g_host_data.active_toast_prio = UX_PRIO_INFO;

                /* 15b. Hyperfocal Lock + Live Auto-ETTR Zone A & Zone D3 integration */
                memset(&g_mock_hyp_peer, 0, sizeof(g_mock_hyp_peer));
                g_mock_hyp_peer.magic = W24_HYPF_MAGIC; g_mock_hyp_peer.version = W24_HYPF_VERSION;
                g_mock_hyp_peer.seq = 5u; g_mock_hyp_peer.locked = 1u;
                g_mock_hyp_peer.hyperfocal_mm = 5280u; g_mock_hyp_peer.near_mm = 2640u;
                g_mock_hyp_peer.far_mm = W24_DIST_INF_MM; g_mock_hyp_peer.focus_dist_mm = 5490u;
                g_mock_hyp_peer.focal_mm = 35u; g_mock_hyp_peer.aperture_x10 = 80u; g_mock_hyp_peer.coc_um = 29u;
                g_mock_hyp_en = 1;

                memset(&g_mock_ettr_peer, 0, sizeof(g_mock_ettr_peer));
                g_mock_ettr_peer.magic = W24_ETTR_MAGIC; g_mock_ettr_peer.version = W24_ETTR_VERSION;
                g_mock_ettr_peer.seq = 9u; g_mock_ettr_peer.active = 1u;
                g_mock_ettr_peer.headroom_ev_x10 = 17; g_mock_ettr_peer.clip_pct_x10 = 0u;
                g_mock_ettr_en = 1;

                CHECK(xpan_build_status_pill_v3(3u, XPAN_HUD_ACTIVE_MODS, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u,
                                                0u, 0u, 11u, 0u, &g_mock_hyp_peer, &g_mock_ettr_peer, NULL, p3, &a3) != 0u &&
                      strstr(p3, "HYP LOCK") != NULL && strstr(p3, "ETTR +1.7EV") != NULL,
                      "W24 Pill v3: surfaces HYP LOCK + ETTR +1.7EV cleanly!");
                /* Clipping ETTR (-0.3EV) switches accent to WARN! */
                g_mock_ettr_peer.headroom_ev_x10 = -3; g_mock_ettr_peer.clip_pct_x10 = 25u;
                CHECK(xpan_build_status_pill_v3(3u, XPAN_HUD_ACTIVE_MODS, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u,
                                                0u, 0u, 11u, 0u, NULL, &g_mock_ettr_peer, NULL, p3, &a3) != 0u &&
                      strstr(p3, "CLIP -0.3EV") != NULL && a3 == XPAN_ACCENT_WARN,
                      "W24 Pill v3: negative ETTR shows CLIP -0.3EV in WARN accent!");
                g_mock_ettr_peer.headroom_ev_x10 = 17; g_mock_ettr_peer.clip_pct_x10 = 0u;

                /* Even in HUD=Active Mods (0), active Hyperfocal Lock auto-surfaces Zone D3 Focus Tape cleanly! */
                memset(g_fb16[0], 0, 640u * 480u * sizeof(u16));
                CHECK(xpan_hook_draw_fb(fake_gfxeng) == 1u && g_host_data.had_telem_pro == 1u &&
                      g_host_data.last_hyp_seq == 5u && g_host_data.last_ettr_seq == 9u,
                      "W24 Zone D3: Hyperfocal Lock auto-surfaces Focus Tape & Near/Far/H readout with zero REC overlap!");
                g_mock_hyp_en = 0; g_mock_ettr_en = 0;

                /* 15c. Digital TC Slate 1-frame optical clapboard card peer render dispatch (0 B cave!) */
                g_mock_slate_armed = 1; g_mock_slate_paints = 0u;
                memset(g_fb16[0], 0, 640u * 480u * sizeof(u16));
                CHECK(xpan_hook_draw_fb(fake_gfxeng) == 1u && g_mock_slate_paints == 1u &&
                      g_host_data.had_slate_card == 1u && g_host_data.slate_draws == 1u &&
                      g_fb16[0][100u * 640u + 100u] == 0xFFFFu,
                      "W24 Digital Slate: dispatches 1-frame optical card directly to OffBitmap!");
                /* Next frame clears slate card cleanly via 2-FB wipe */
                CHECK(xpan_hook_draw_fb(fake_gfxeng) == 1u && g_host_data.had_slate_card == 0u,
                      "W24 Digital Slate: cleans up after 1-frame optical flash!");

                /* 16. WAVE 25 PEER HOOKS:
                 *     (a) Universal Software AF Focus Range Limiter ([AF LIM 1.2M-3.8M] in Zone D3 + AF LIM in Zone A)
                 *     (b) Astro & Macro Lab 650nm Star HFR / Stack HUD OffBitmap peer dispatch (0 B cave!) */
                memset(&g_mock_hyp_peer, 0, sizeof(g_mock_hyp_peer));
                g_mock_hyp_peer.magic = W24_HYPF_MAGIC; g_mock_hyp_peer.version = W24_HYPF_VERSION;
                g_mock_hyp_peer.seq = 12u; g_mock_hyp_peer.locked = 0u;
                g_mock_hyp_peer.lim_active = 1u; g_mock_hyp_peer.lim_lo_dm = 12u; g_mock_hyp_peer.lim_hi_dm = 38u;
                g_mock_hyp_en = 1;
                CHECK(xpan_build_status_pill_v3(3u, XPAN_HUD_ACTIVE_MODS, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u,
                                                0u, 0u, 0u, 0u, &g_mock_hyp_peer, NULL, NULL, p3, &a3) != 0u &&
                      strstr(p3, "AF LIM") != NULL && a3 == XPAN_ACCENT_TEAL,
                      "W25 Pill v3: surfaces AF LIM in TEAL accent when focus_rack lim_active==1!");
                /* Even in HUD=Active Mods (0) with no DoF optics, lim_active==1 auto-surfaces Zone D3! */
                memset(g_fb16[0], 0, 640u * 480u * sizeof(u16));
                g_host_data.had_telem_pro = 0u;
                u32 d3_lim0 = g_host_data.telem_pro_draws;
                CHECK(xpan_hook_draw_fb(fake_gfxeng) == 1u && g_host_data.had_telem_pro == 1u &&
                      g_host_data.telem_pro_draws == d3_lim0 + 1u,
                      "W25 Zone D3: AF Limiter [AF LIM 1.2M-3.8M] auto-surfaces Zone D3 in Active Mods mode!");
                u32 lim_d3_px = 0u, lim_d3_leak = 0u;
                for (u32 y = 80u; y < 360u; y++) {
                    for (u32 x = 0u; x < 640u; x++) {
                        if (g_fb16[0][y * 640u + x] != 0u) {
                            if (x >= 56u && x <= 583u && y >= 82u && y <= 117u) lim_d3_px++;
                            else lim_d3_leak++;
                        }
                    }
                }
                CHECK(lim_d3_px > 10000u && lim_d3_leak == 0u,
                      "W25 Zone D3: AF Limiter badge stays 100% inside [56..583, 82..117]!");
                /* Unencoded bounds (0/0 -> [AF LIM]) & INF bound (12/0xFFFF -> [AF LIM 1.2M-INF]) also paint cleanly */
                g_mock_hyp_peer.lim_lo_dm = 0u; g_mock_hyp_peer.lim_hi_dm = 0u; g_mock_hyp_peer.seq = 13u;
                CHECK(xpan_hook_draw_fb(fake_gfxeng) == 1u && g_host_data.had_telem_pro == 1u,
                      "W25 Zone D3: unencoded [AF LIM] renders cleanly");
                g_mock_hyp_peer.lim_lo_dm = 12u; g_mock_hyp_peer.lim_hi_dm = 0xFFFFu; g_mock_hyp_peer.seq = 14u;
                CHECK(xpan_hook_draw_fb(fake_gfxeng) == 1u && g_host_data.had_telem_pro == 1u,
                      "W25 Zone D3: [AF LIM 1.2M-INF] renders cleanly");
                g_mock_hyp_en = 0;
                CHECK(xpan_hook_draw_fb(fake_gfxeng) == 1u && g_host_data.had_telem_pro == 0u,
                      "W25 Zone D3: turning AF Limiter OFF clears Zone D3 cleanly");

                /* 16b. Astro & Macro Lab 650nm HFR / Bulb Stack peer OffBitmap dispatch (0 B cave!) */
                g_mock_astro_armed = 1; g_mock_astro_paints = 0u;
                g_host_data.had_astro_hud = 0u; g_host_data.astro_draws = 0u;
                memset(g_fb16[0], 0, 640u * 480u * sizeof(u16));
                CHECK(xpan_hook_draw_fb(fake_gfxeng) == 1u && g_mock_astro_paints == 1u &&
                      g_host_data.had_astro_hud == 1u && g_host_data.astro_draws == 1u &&
                      g_fb16[0][200u * 640u + 200u] == 0xF00Fu,
                      "W25 Astro Peer Hook: dispatches 650nm HFR/Stack HUD directly to OffBitmap!");
                /* Turn off Astro HUD -> triggers clean 2-FB wipe and clears had_astro_hud! */
                g_mock_astro_armed = 0;
                CHECK(xpan_hook_draw_fb(fake_gfxeng) == 1u && g_host_data.had_astro_hud == 0u &&
                      g_mock_astro_paints == 1u,
                      "W25 Astro Peer Hook: turning off clears had_astro_hud cleanly via 2-FB wipe!");
                CHECK(xpan_hook_draw_fb(fake_gfxeng) == 1u && g_host_data.clear_ticks == 0u,
                      "W25 Astro Peer Hook: 2-FB wipe finishes with 0 residual ticks!");

                /* 17. WAVE 26 LIVE FILM FX PEER HOOK (`film_fx_live_c2_v1`, 'FFXL' @ 0x05ADDAD8, 0 B cave!):
                 *     Verifies dispatch, strict layering UNDER XPAN bars / Frame Guides / Focus Rack / Astro / Sony HUD,
                 *     mutual exclusion vs scope_osd False Color/EL Zone, and clean 2-FB wipe on disable! */
                memset(g_peers, 0, sizeof(g_peers));
                g_sysmode = 2u; g_active_sid = 0u; g_fb_w = 640u; g_fb_h = 480u; g_fb_rowpx = 640u; g_fb_fmt = 1u; g_fb_idx = 0u;
                g_scope_mock_present = 0; g_scope_mock_mode = 0u;
                g_host_data.had_ffx_hud = 0u; g_host_data.ffx_draws = 0u;
                g_mock_ffx_armed = 1; g_mock_ffx_paints = 0u;
                g_mock_astro_armed = 1;
                g_host_data.mode = XPAN_MODE_65_24; /* Stills 65:24 XPAN opaque black bars */
                g_fg_present = 1;
                CHECK(fg_grid_commit(1190u) == 1u, "W26 FFX layering: commit Golden Section grid");
                g_host_data.toast_active = 0u; g_host_data.toast_pending = 0u;
                g_fcrk_hud.active = 1; g_fcrk_hud.accent = XPAN_ACCENT_TEAL; g_fcrk_hud.prog_pct = 50u; g_fcrk_hud.seq = 77u;
                strcpy(g_fcrk_hud.text, "[RACK A->B 50%]");
                memset(g_fb16[0], 0, 640u * 480u * sizeof(u16));
                CHECK(xpan_hook_draw_fb(fake_gfxeng) == 1u && g_mock_ffx_paints == 1u &&
                      g_host_data.had_ffx_hud == 1u && g_host_data.ffx_draws == 1u,
                      "W26 FFX Peer Hook: dispatches Live Film FX OffBitmap render cleanly!");
                CHECK(g_fb16[0][240u * 640u + 320u] == 0xF30Au,
                      "W26 FFX Layering: open viewport receives 800T halation (0xF30A)");
                CHECK(g_fb16[0][16u * 640u + 50u] == 0xFFFFu,
                      "W26 FFX Layering: Sony HUD (0xFFFF) sits 100% ON TOP of Live Film FX");
                CHECK(g_fb16[0][10u * 640u + 10u] == XPAN_RGBA4444_BLACK,
                      "W26 FFX Layering: XPAN 65:24 black bar stays 100% pure black ON TOP of Live Film FX (0 red bleed!)");
                CHECK((g_fb16[0][200u * 640u + 244u] & 0x0FF0u) == 0x0EB0u ||
                      (((g_fb16[0][200u * 640u + 244u] >> 8) & 0xFu) >= 12u &&
                       ((g_fb16[0][200u * 640u + 244u] >> 4) & 0xFu) >= 8u),
                      "W26 FFX Layering: Frame Guides Golden Section hairline stays unbroken ON TOP of Live Film FX!");
                CHECK(g_fb16[0][200u * 640u + 200u] == 0xF00Fu,
                      "W26 FFX Layering: Astro 650nm HUD stays 100% pure crimson ON TOP of Live Film FX!");
                CHECK(g_fb16[0][425u * 640u + 320u] != 0xF30Au && g_fb16[0][425u * 640u + 320u] != 0x0000u,
                      "W26 FFX Layering: Focus Rack HUD pill stays ON TOP of Live Film FX!");

                /* Mutual exclusion: when scope_osd False Color (4) or EL Zone (9) is active, ffx_fn yields cleanly (0 draws)! */
                g_host_data.mode = XPAN_MODE_OFF; g_fg_present = 0; g_mock_astro_armed = 0; g_fcrk_hud.active = 0;
                g_scope_mock_present = 1; g_scope_mock_mode = 9u; /* EL Zone */
                u32 ffx_before_excl = g_host_data.ffx_draws;
                (void)xpan_hook_draw_fb(fake_gfxeng);
                CHECK(g_host_data.ffx_draws == ffx_before_excl && g_host_data.had_ffx_hud == 0u,
                      "W26 FFX Mutual Exclusion: yields cleanly to scope_osd EL Zone (0 draws, had_ffx_hud==0)");

                /* Non-fullfield scope_osd Waveform (1) stacks cleanly with Live Film FX! */
                g_scope_mock_mode = 1u; g_sysmode = 3u;
                g_host_data.toast_active = 0u; g_host_data.toast_pending = 0u;
                CHECK(xpan_hook_draw_fb(fake_gfxeng) == 1u && g_host_data.ffx_draws == ffx_before_excl + 1u &&
                      g_host_data.had_ffx_hud == 1u,
                      "W26 FFX Stacking: runs cleanly alongside scope_osd Waveform (mode 1)!");

                /* Deactivate Live Film FX -> clean 2-FB wipe leaves 0 residual ticks! */
                g_mock_ffx_armed = 0; g_scope_mock_present = 0; g_scope_mock_mode = 0u;
                g_host_data.toast_active = 0u; g_host_data.toast_pending = 0u;
                (void)xpan_hook_draw_fb(fake_gfxeng);
                CHECK(g_host_data.had_ffx_hud == 0u && g_host_data.clear_ticks == 1u,
                      "W26 FFX Deactivate: clears had_ffx_hud and starts 2-FB clean wipe");
                (void)xpan_hook_draw_fb(fake_gfxeng);
                CHECK(g_host_data.clear_ticks == 0u,
                      "W26 FFX Deactivate: 2-FB wipe finishes cleanly with 0 residual ticks!");

                /* 18. WAVE 30 CONTINUITY GHOST / ONION-SKIN & SPOT IRE PEER HOOK (`ghost_overlay_c2_v1`, 'GHST' @ 0x05AB8C10, 0 B cave!):
                 *     Verifies dispatch, strict layering UNDER Sony HUD / XPAN bars / Astro, mutual exclusion vs scope_osd EL Zone,
                 *     coexistence alongside scope_osd Waveform, and clean 2-FB wipe on disable! */
                g_sysmode = 2u; g_active_sid = 0u; g_scope_mock_present = 0; g_scope_mock_mode = 0u;
                g_host_data.had_ghost_hud = 0u; g_host_data.ghost_draws = 0u;
                g_mock_ghost_armed = 1; g_mock_ghost_paints = 0u;
                g_mock_astro_armed = 1; g_host_data.mode = XPAN_MODE_65_24;
                g_host_data.toast_active = 0u; g_host_data.toast_pending = 0u;
                memset(g_fb16[0], 0, 640u * 480u * sizeof(u16));
                CHECK(xpan_hook_draw_fb(fake_gfxeng) == 1u && g_mock_ghost_paints == 1u &&
                      g_host_data.had_ghost_hud == 1u && g_host_data.ghost_draws == 1u,
                      "W30 Ghost Peer Hook: dispatches Continuity Ghost & Spot IRE OffBitmap render cleanly!");
                CHECK(g_fb16[0][220u * 640u + 320u] == 0x0CF8u && g_fb16[0][260u * 640u + 320u] == 0x3DFCu,
                      "W30 Ghost Layering: open viewport receives onion-skin (0x0CF8) & Spot IRE badge (0x3DFC)");
                CHECK(g_fb16[0][16u * 640u + 50u] == 0xFFFFu,
                      "W30 Ghost Layering: Sony HUD (0xFFFF) sits 100% ON TOP of Continuity Ghost");
                CHECK(g_fb16[0][10u * 640u + 10u] == XPAN_RGBA4444_BLACK,
                      "W30 Ghost Layering: XPAN 65:24 black bar stays 100% pure black ON TOP of Continuity Ghost");
                CHECK(g_fb16[0][200u * 640u + 200u] == 0xF00Fu,
                      "W30 Ghost Layering: Astro 650nm HUD stays 100% pure crimson ON TOP of Continuity Ghost");
                g_host_data.mode = XPAN_MODE_OFF; g_mock_astro_armed = 0;
                g_scope_mock_present = 1; g_scope_mock_mode = 9u; /* EL Zone */
                u32 gh_before_excl = g_host_data.ghost_draws;
                (void)xpan_hook_draw_fb(fake_gfxeng);
                CHECK(g_host_data.ghost_draws == gh_before_excl && g_host_data.had_ghost_hud == 0u,
                      "W30 Ghost Mutual Exclusion: yields cleanly to scope_osd EL Zone (0 draws, had_ghost_hud==0)");
                g_scope_mock_mode = 1u; g_sysmode = 3u;
                g_host_data.toast_active = 0u; g_host_data.toast_pending = 0u;
                CHECK(xpan_hook_draw_fb(fake_gfxeng) == 1u && g_host_data.ghost_draws == gh_before_excl + 1u &&
                      g_host_data.had_ghost_hud == 1u,
                      "W30 Ghost Stacking: runs cleanly alongside scope_osd Waveform (mode 1)!");
                g_mock_ghost_armed = 0; g_scope_mock_present = 0; g_scope_mock_mode = 0u;
                g_host_data.toast_active = 0u; g_host_data.toast_pending = 0u;
                (void)xpan_hook_draw_fb(fake_gfxeng);
                CHECK(g_host_data.had_ghost_hud == 0u && g_host_data.clear_ticks == 1u,
                      "W30 Ghost Deactivate: clears had_ghost_hud and starts 2-FB clean wipe");
                (void)xpan_hook_draw_fb(fake_gfxeng);
                CHECK(g_host_data.clear_ticks == 0u,
                      "W30 Ghost Deactivate: 2-FB wipe finishes cleanly with 0 residual ticks!");

                /* 19. WAVE 31 CINEMA FEEL & PEER COMPOSITORS:
                 *     (a) Subtlety #1: Crisp 3 px ARRI-Style Crimson REC Tally Frame (`0xF22F`, y=48..431, 0 px bar overlap!)
                 *     (b) Subtlety #2: Zero-Distraction Rolling (suppress UX_PRIO_INFO during REC, keep ACTION/WARN/CRIT!)
                 *     (c) Subtlety #3: Master Clean-View (HUD=Off mutes REC Tally/Audio/Vitals/FIZ/FocusTape, keeps PRX!/48C, restores cleanly!)
                 *     (d) All 3 Wave 31 Peer Compositors ('AUDL', 'VITL', 'FIZC') live dispatch + 2-FB clean wipe! */
                g_sysmode = 3u; g_active_sid = 0u; g_fb_w = 640u; g_fb_h = 480u; g_fb_rowpx = 640u; g_fb_fmt = 1u; g_fb_idx = 0u;
                g_host_data.hud_mode = XPAN_HUD_ACTIVE_MODS;
                g_host_data.toast_active = 0u; g_host_data.toast_pending = 0u; g_host_data.active_toast_prio = UX_PRIO_INFO;
                g_host_data.had_rec_tally = 0u; g_host_data.rec_tally_draws = 0u;
                g_mock_rec_active = 0u;
                memset(g_fb16[0], 0, 640u * 480u * sizeof(u16));
                CHECK(xpan_hook_draw_fb(fake_gfxeng) == 1u && g_host_data.had_rec_tally == 0u &&
                      g_host_data.rec_tally_draws == 0u && g_fb16[0][48u * 640u + 10u] == 0u,
                      "W31 REC Tally: rec==0 renders 0 px (Pure Stock rule!)");

                /* 19a. Engage rec==1 -> 3 px ARRI Crimson (`0xF22F`) strictly inside y=48..431 (0 px in y<48 & y>=432!) */
                g_mock_rec_active = 1u;
                memset(g_fb16[0], 0, 640u * 480u * sizeof(u16));
                CHECK(xpan_hook_draw_fb(fake_gfxeng) == 1u && g_host_data.had_rec_tally == 1u &&
                      g_host_data.rec_tally_draws == 1u,
                      "W31 REC Tally: rec==1 draws 3px ARRI crimson tally frame");
                u32 tally_top_leak = 0u, tally_bot_leak = 0u, tally_ok = 0u;
                for (u32 y = 0u; y < 480u; y++) {
                    for (u32 x = 0u; x < 640u; x++) {
                        if (g_fb16[0][y * 640u + x] == XPAN_RGBA4444_TALLY) {
                            if (y < 48u) tally_top_leak++;
                            else if (y >= 432u) tally_bot_leak++;
                            else tally_ok++;
                        }
                    }
                }
                CHECK(tally_top_leak == 0u && tally_bot_leak == 0u && tally_ok > 5000u &&
                      g_fb16[0][48u * 640u + 10u] == XPAN_RGBA4444_TALLY &&
                      g_fb16[0][431u * 640u + 630u] == XPAN_RGBA4444_TALLY &&
                      g_fb16[0][240u * 640u + 1u] == XPAN_RGBA4444_TALLY &&
                      g_fb16[0][240u * 640u + 638u] == XPAN_RGBA4444_TALLY &&
                      g_fb16[0][16u * 640u + 50u] == 0xFFFFu,
                      "W31 REC Tally: 0 px on y<48 & y>=432, crisp 0xF22F perimeter + corners, Sony HUD preserved!");

                /* Disappear the exact millisecond rec==0 -> 2-FB clean wipe! */
                g_mock_rec_active = 0u;
                (void)xpan_hook_draw_fb(fake_gfxeng);
                CHECK(g_host_data.had_rec_tally == 0u && g_host_data.clear_ticks == 1u &&
                      g_fb16[0][48u * 640u + 10u] == 0u,
                      "W31 REC Tally: rec==0 wipes tally immediately on FB0");
                (void)xpan_hook_draw_fb(fake_gfxeng);
                CHECK(g_host_data.clear_ticks == 0u, "W31 REC Tally: 2-FB wipe finishes cleanly");

                /* 19b. Subtlety #2: Zero-Distraction Rolling (mid-REC UX_PRIO_INFO suppressed, ACTION & WARN/CRIT pass!) */
                g_mock_rec_active = 1u;
                g_host_data.toast_active = 0u; g_host_data.toast_pending = 0u;
                g_host_data.toast_rec_suppressed = 0u;
                u32 tr_before_info = g_host_data.toast_triggers;
                CHECK(ux_post_toast_bus(&g_host_data.ux_bus, UX_SRC_VITALS, UX_PRIO_INFO, UX_ACCENT_CYAN,
                                        1500u, 0u, "TEMP 41C NOMINAL") == 1,
                      "W31 REC Filter: publish UX_PRIO_INFO during REC");
                CHECK(xpan_hook_draw_fb(fake_gfxeng) == 1u && g_host_data.toast_active == 0u &&
                      g_host_data.toast_triggers == tr_before_info && g_host_data.toast_rec_suppressed >= 1u,
                      "W31 REC Filter: UX_PRIO_INFO silently suppressed while rec==1!");
                /* UX_PRIO_ACTION (e.g. Auto-Log / manual switch) passes immediately during REC! */
                CHECK(ux_post_toast_bus(&g_host_data.ux_bus, UX_SRC_SLATE, UX_PRIO_ACTION, UX_ACCENT_TEAL,
                                        2000u, UX_TF_REPLACE_SRC, "R01 S01 T01 * AUTO-LOGGING") == 1,
                      "W31 REC Filter: publish UX_PRIO_ACTION during REC");
                CHECK(xpan_hook_draw_fb(fake_gfxeng) == 1u && g_host_data.toast_active == 1u &&
                      strcmp((const char *)g_host_data.active_toast_text, "R01 S01 T01 * AUTO-LOGGING") == 0,
                      "W31 REC Filter: UX_PRIO_ACTION renders immediately during rec==1!");
                /* UX_PRIO_CRIT / UX_PRIO_WARN (48C Thermal Shield / Audio CLIP!) preempts & renders immediately! */
                CHECK(ux_post_toast_bus(&g_host_data.ux_bus, UX_SRC_AUDIO, UX_PRIO_CRIT, UX_ACCENT_WARN,
                                        3000u, UX_TF_REPLACE_SRC, "AUDIO CLIP! -0.1 DBFS") == 1,
                      "W31 REC Filter: publish UX_PRIO_CRIT during REC");
                CHECK(xpan_hook_draw_fb(fake_gfxeng) == 1u && g_host_data.toast_active == 1u &&
                      g_host_data.active_toast_prio == UX_PRIO_CRIT &&
                      strcmp((const char *)g_host_data.active_toast_text, "AUDIO CLIP! -0.1 DBFS") == 0,
                      "W31 REC Filter: UX_PRIO_CRIT renders immediately during rec==1!");
                g_host_data.toast_active = 0u; g_host_data.toast_pending = 0u; g_host_data.active_toast_prio = UX_PRIO_INFO;

                /* 19c + 19d. Wave 31 Peer Compositors ('AUDL', 'VITL', 'FIZC') + Master Clean-View (HUD=Off) Mute & Restore! */
                g_mock_audio_armed = 1;  g_mock_audio_paints = 0u;  g_host_data.audio_draws = 0u;
                g_mock_vitals_armed = 1; g_mock_vitals_paints = 0u; g_host_data.vitals_draws = 0u;
                g_mock_fiz_armed = 1;    g_mock_fiz_paints = 0u;    g_host_data.fiz_draws = 0u;
                g_mock_rec_active = 1u;
                g_host_data.hud_mode = XPAN_HUD_ACTIVE_MODS;
                memset(g_fb16[0], 0, 640u * 480u * sizeof(u16));
                CHECK(xpan_hook_draw_fb(fake_gfxeng) == 1u &&
                      g_host_data.had_audio_hud == 1u  && g_host_data.audio_draws == 1u  && g_fb16[0][400u * 640u + 80u] == 0x1CFDu &&
                      g_host_data.had_vitals_hud == 1u && g_host_data.vitals_draws == 1u && g_fb16[0][64u * 640u + 560u] == 0x3BFDu &&
                      g_host_data.had_fiz_hud == 1u    && g_host_data.fiz_draws == 1u    && g_fb16[0][396u * 640u + 320u] == 0xFA2Eu &&
                      g_host_data.had_rec_tally == 1u,
                      "W31 Peers: AUDL, VITL, FIZC & REC Tally all composite cleanly together in Active Mods!");

                /* Engage Master Clean-View (HUD=Off): mutes REC Tally, Audio VU, Vitals HUD, FIZ Track & Focus Tape! */
                g_host_data.hud_mode = XPAN_HUD_OFF;
                g_host_data.toast_active = 0u; g_host_data.toast_pending = 0u;
                memset(g_fb16[0], 0, 640u * 480u * sizeof(u16));
                CHECK(xpan_hook_draw_fb(fake_gfxeng) == 1u &&
                      g_host_data.had_rec_tally == 0u && g_host_data.had_audio_hud == 0u &&
                      g_host_data.had_vitals_hud == 0u && g_host_data.had_fiz_hud == 0u &&
                      g_host_data.had_telem_pro == 0u &&
                      g_fb16[0][48u * 640u + 10u] == 0u && g_fb16[0][400u * 640u + 80u] == 0u &&
                      g_fb16[0][64u * 640u + 560u] == 0u && g_fb16[0][396u * 640u + 320u] == 0u,
                      "W31 Clean-View: HUD=Off mutes REC Tally, Audio VU, Vitals HUD, FIZ Track & Focus Tape cleanly!");

                /* Clean-View STILL preserves critical safety warnings: Zone A PRX!/65C! AND P0 48C Thermal Shield toast! */
                char pcv[72]; u32 acv = 0u;
                struct xpan_cinema_telem tcv; memset(&tcv, 0, sizeof(tcv));
                tcv.imager_temp_c = 65; tcv.batt_mv = 7800u;
                CHECK(xpan_build_status_pill_v3(3u, XPAN_HUD_OFF, 0u, 2u, 2u, 2u, 0u, 0u, 0u, 0u, 0u, 1u,
                                                0u, 0u, 0u, 1u, NULL, NULL, &tcv, pcv, &acv) != 0u &&
                      strstr(pcv, "PRX!") != NULL && strstr(pcv, "65C!") != NULL &&
                      strstr(pcv, "OG 5.7K") == NULL && acv == XPAN_ACCENT_WARN,
                      "W31 Clean-View: HUD=Off preserves PRX! + 65C! safety pill while hiding normal mod tags!");
                CHECK(ux_post_toast_bus(&g_host_data.ux_bus, UX_SRC_VITALS, UX_PRIO_CRIT, UX_ACCENT_WARN,
                                        3000u, UX_TF_REPLACE_SRC, "48C THERMAL SHIELD ENGAGED") == 1,
                      "W31 Clean-View: publish 48C Thermal Shield P0 CRIT toast");
                CHECK(xpan_hook_draw_fb(fake_gfxeng) == 1u && g_host_data.toast_active == 1u &&
                      g_host_data.had_toast_drawn == 1u &&
                      strcmp((const char *)g_host_data.active_toast_text, "48C THERMAL SHIELD ENGAGED") == 0,
                      "W31 Clean-View: P0 48C Thermal Shield toast still renders even in HUD=Off!");

                /* Switch Cinema HUD back to Active Mods -> all active peers + REC Tally restore instantly! */
                g_host_data.hud_mode = XPAN_HUD_ACTIVE_MODS;
                g_host_data.toast_active = 0u; g_host_data.toast_pending = 0u;
                CHECK(xpan_hook_draw_fb(fake_gfxeng) == 1u &&
                      g_host_data.had_rec_tally == 1u && g_host_data.had_audio_hud == 1u &&
                      g_host_data.had_vitals_hud == 1u && g_host_data.had_fiz_hud == 1u &&
                      g_host_data.audio_draws == 2u && g_host_data.vitals_draws == 2u && g_host_data.fiz_draws == 2u,
                      "W31 Clean-View Restore: switching HUD back immediately restores AUDL, VITL, FIZC & REC Tally!");

                /* Clean teardown of Wave 31 mocks -> 2-FB wipe finishes cleanly */
                g_mock_rec_active = 0u; g_mock_audio_armed = 0; g_mock_vitals_armed = 0; g_mock_fiz_armed = 0;
                (void)xpan_hook_draw_fb(fake_gfxeng);
                (void)xpan_hook_draw_fb(fake_gfxeng);
                CHECK(g_host_data.clear_ticks == 0u && g_host_data.had_audio_hud == 0u &&
                      g_host_data.had_vitals_hud == 0u && g_host_data.had_fiz_hud == 0u &&
                      g_host_data.had_rec_tally == 0u,
                      "W31 Peers & Tally Teardown: 2-FB clean wipe leaves 0 residual ticks!");

                /* 20. WAVE 32.3 SMART PROGRESSIVE SWIPE CLEAN UI & PLAIN "Off" LABEL:
                 *     (a) Cinema HUD Off toast is plain "HUD * OFF" (no parenthetical "(STOCK UI)")
                 *     (b) Pure-stock LiveView publishes swipe_has_overlays == 0 (100% silent on native swipe!)
                 *     (c) Active Cinema Lab overlays publish swipe_has_overlays == 1 (preserved during brief hints!)
                 *     (d) swipe_clean_mute == 1 mutes ALL floating Cinema Lab overlays (Zone A/D3, Guides, XPAN,
                 *         Audio, Vitals, FIZ, REC Tally, Idle Focus Rack, Live Film FX, Ghost, Astro) with 2-FB wipe,
                 *         while ALWAYS preserving P0 warnings (PRX!/65C!), active Focus Rack pull, Slate, & swipe hints!
                 *     (e) Manual Menu Cinema HUD commit resets swipe_clean_mute == 0 cleanly! */
                CHECK(hud_commit(HUD_ALIASES[XPAN_HUD_OFF]) == 1u &&
                      strcmp((const char *)g_host_data.active_toast_text, "HUD \xC2\xB7 OFF") == 0,
                      "W32.3 HUD Off toast normalized to plain HUD * OFF");
                CHECK(hud_commit(HUD_ALIASES[XPAN_HUD_ACTIVE_MODS]) == 1u,
                      "W32.3 restore HUD Active Mods");

                /* (b) Pure-stock LiveView -> swipe_has_overlays == 0 */
                memset(g_peers, 0, sizeof(g_peers));
                g_sysmode = 2u; g_active_sid = 0u; g_host_data.mode = XPAN_MODE_OFF;
                g_host_data.toast_active = 0u; g_host_data.toast_pending = 0u;
                g_host_data.swipe_clean_mute = 0u; g_host_data.swipe_has_overlays = 1u;
                g_fg_present = 0; g_mock_astro_armed = 0; g_mock_ffx_armed = 0; g_mock_ghost_armed = 0;
                g_mock_audio_armed = 0; g_mock_vitals_armed = 0; g_mock_fiz_armed = 0; g_mock_rec_active = 0u;
                g_fcrk_hud.active = 0; g_mock_hyp_en = 0; g_mock_ettr_en = 0;
                memset(&g_mock_telem, 0, sizeof(g_mock_telem));
                g_mock_telem.imager_temp_c = XPAN_TEMP_INVALID; g_mock_telem.board_temp_c = XPAN_TEMP_INVALID;
                (void)xpan_hook_draw_fb(fake_gfxeng);
                CHECK(g_host_data.swipe_has_overlays == 0u,
                      "W32.3 Pure Stock LiveView sets swipe_has_overlays == 0 (no swipe hint spam)");

                /* (c) Zone A mod pill alone sets swipe_has_overlays == 1 AND keeps it 1 during a brief Zone B hint toast! */
                g_sysmode = 3u; g_peers[XPAN_PEER_OG].present = 1; g_peers[XPAN_PEER_OG].last = 1u; /* OG 4K */
                (void)xpan_hook_draw_fb(fake_gfxeng);
                CHECK(g_host_data.had_status_pill == 1u && g_host_data.swipe_has_overlays == 1u,
                      "W32.3 Active OG 4K Zone A pill sets swipe_has_overlays == 1");
                CHECK(ux_post_toast_bus(&g_host_data.ux_bus, 32u, UX_PRIO_WARN, UX_ACCENT_SLATE,
                                        1400u, UX_TF_REPLACE_SRC, "SWIPE RIGHT AGAIN \xC2\xB7 CLEAN VIEW") == 1,
                      "W32.3 Post mid-swipe hint toast via UXMB");
                CHECK(xpan_hook_draw_fb(fake_gfxeng) == 1u && g_host_data.had_toast_drawn == 1u &&
                      g_host_data.swipe_has_overlays == 1u,
                      "W32.3 swipe_has_overlays stays 1 while brief Zone B hint toast yields Zone A pill!");

                /* (d) Engage ALL floating Cinema Lab overlays, then flip swipe_clean_mute = 1 -> total Clean Optical View! */
                g_host_data.toast_active = 0u; g_host_data.toast_pending = 0u;
                g_host_data.hud_mode = XPAN_HUD_FULL_PRO;
                g_mock_telem.focal_mm = 35u; g_mock_telem.aperture_x10 = 14u; g_mock_telem.focus_dist_mm = 2000u;
                g_mock_telem.imager_temp_c = 42; g_mock_telem.batt_mv = 7800u;
                g_fg_present = 1; CHECK(fg_grid_commit(1190u) == 1u, "W32.3 arm Frame Guides grid");
                g_mock_astro_armed = 1; g_mock_ffx_armed = 1; g_mock_ghost_armed = 1;
                g_mock_audio_armed = 1; g_mock_vitals_armed = 1; g_mock_fiz_armed = 1; g_mock_rec_active = 1u;
                g_fcrk_hud.active = 1; g_fcrk_hud.prog_pct = 0xFFFFFFFFu; g_fcrk_hud.seq = 91u;
                strcpy(g_fcrk_hud.text, "A:1.2M | B:3.8M");
                CHECK(xpan_hook_draw_fb(fake_gfxeng) == 1u &&
                      g_host_data.had_fg_drawn == 1u && g_host_data.had_telem_pro == 1u &&
                      g_host_data.had_astro_hud == 1u && g_host_data.had_ffx_hud == 1u &&
                      g_host_data.had_ghost_hud == 1u && g_host_data.had_audio_hud == 1u &&
                      g_host_data.had_vitals_hud == 1u && g_host_data.had_fiz_hud == 1u &&
                      g_host_data.had_rec_tally == 1u && g_host_data.had_fcrk_hud == 1u &&
                      g_host_data.swipe_has_overlays == 1u,
                      "W32.3 Pre-Swipe: all 10 floating Cinema Lab overlays active");

                /* Swipe Right -> Clean Optical View (swipe_clean_mute = 1) + brief hint toast! */
                g_host_data.swipe_clean_mute = 1u;
                CHECK(ux_post_toast_bus(&g_host_data.ux_bus, 32u, UX_PRIO_WARN, UX_ACCENT_SLATE,
                                        1400u, UX_TF_REPLACE_SRC, "CLEAN VIEW \xC2\xB7 SWIPE LEFT TO SHOW") == 1,
                      "W32.3 Post Clean View confirmation hint");
                CHECK(xpan_hook_draw_fb(fake_gfxeng) == 1u &&
                      g_host_data.had_fg_drawn == 0u && g_host_data.had_telem_pro == 0u &&
                      g_host_data.had_astro_hud == 0u && g_host_data.had_ffx_hud == 0u &&
                      g_host_data.had_ghost_hud == 0u && g_host_data.had_audio_hud == 0u &&
                      g_host_data.had_vitals_hud == 0u && g_host_data.had_fiz_hud == 0u &&
                      g_host_data.had_rec_tally == 0u && g_host_data.had_fcrk_hud == 0u &&
                      g_host_data.had_toast_drawn == 1u && g_host_data.toast_dur_ms == 1400u &&
                      strstr((const char *)g_host_data.active_toast_text, "CLEAN VIEW") != NULL,
                      "W32.3 Swipe Clean View mutes ALL 10 floating overlays while rendering brief 1.4s hint!");

                /* In Clean View: active Focus Rack pull (prog<=100), 1-frame Slate, AND P0 65C!/PRX! STILL render! */
                g_host_data.toast_active = 0u; g_host_data.toast_pending = 0u;
                g_fcrk_hud.prog_pct = 55u; g_fcrk_hud.seq = 92u;
                g_mock_slate_armed = 1; g_mock_slate_paints = 0u;
                g_mock_telem.imager_temp_c = 66;
                CHECK(xpan_hook_draw_fb(fake_gfxeng) == 1u &&
                      g_host_data.had_fcrk_hud == 1u && g_host_data.had_slate_card == 1u &&
                      g_host_data.had_status_pill == 1u &&
                      g_host_data.had_fg_drawn == 0u && g_host_data.had_audio_hud == 0u &&
                      g_host_data.had_ffx_hud == 0u && g_host_data.had_ghost_hud == 0u,
                      "W32.3 Clean View preserves active Focus Rack pull, 1-frame Slate & P0 66C! safety pill!");

                /* Also verify XPAN bars muted in Stills Clean View */
                g_sysmode = 2u; g_host_data.mode = XPAN_MODE_65_24; g_host_data.watch_xpan_mode = XPAN_MODE_65_24; g_fcrk_hud.active = 0; g_mock_telem.imager_temp_c = 42;
                (void)xpan_hook_draw_fb(fake_gfxeng);
                CHECK(g_host_data.had_bars_drawn == 0u, "W32.3 Clean View mutes XPAN framing bars in Stills");
                g_host_data.mode = XPAN_MODE_OFF;
                g_host_data.watch_xpan_mode = XPAN_MODE_OFF;
                g_mock_slate_armed = 0;

                /* Wave 33.2 Default-ON Cinema Overlays: BOTH Swipe Stage-1 AND boot-in DISP=NO_INFO keep ALL
                 * enabled Cinema Lab overlays visible immediately without waiting for a swipe!
                 * ONLY MONITOR_OFF (6), HUD=Off, or explicit swipe_clean_mute==1 hides them! */
                g_sysmode = 3u; g_active_sid = 11u; g_mock_telem.disp_mode = XPAN_DISP_NO_INFO;
                g_host_data.swipe_clean_mute = 0u;
                g_host_data.swipe_saved_disp = 0u; /* Booted directly in DISP=NO_INFO without ever swiping! */
                g_fcrk_hud.active = 1; g_fcrk_hud.prog_pct = 0xFFFFFFFFu;
                g_host_data.toast_active = 0u; g_host_data.toast_pending = 0u;
                CHECK(xpan_hook_draw_fb(fake_gfxeng) == 1u &&
                      g_host_data.had_status_pill == 1u && g_host_data.had_telem_pro == 1u &&
                      g_host_data.had_fg_drawn == 1u && g_host_data.had_audio_hud == 1u &&
                      g_host_data.had_vitals_hud == 1u && g_host_data.had_ghost_hud == 1u &&
                      g_host_data.had_fcrk_hud == 1u && g_host_data.swipe_has_overlays == 1u,
                      "W33.2 Default-ON: Booting in DISP=NO_INFO renders ALL Cinema Lab overlays immediately!");
                /* Auto-unmute on enabling ANY Cinema Lab overlay (non-swipe UX_PRIO_ACTION toast clears swipe_clean_mute!) */
                g_host_data.swipe_clean_mute = 1u;
                CHECK(ux_post_toast_bus(&g_host_data.ux_bus, UX_SRC_VITALS, UX_PRIO_ACTION, UX_ACCENT_CYAN,
                                        1800u, UX_TF_REPLACE_SRC, "VITALS * HUD PILL ON") == 1,
                      "W33.2 Auto-Unmute: post UX_PRIO_ACTION from Cinema Vitals while swipe_clean_mute==1");
                CHECK(xpan_hook_draw_fb(fake_gfxeng) == 1u &&
                      g_host_data.swipe_clean_mute == 0u &&
                      g_host_data.had_vitals_hud == 1u && g_host_data.had_audio_hud == 1u &&
                      g_host_data.had_ghost_hud == 1u && g_host_data.had_fg_drawn == 1u,
                      "W33.2 Auto-Unmute: enabling Cinema Vitals immediately clears swipe_clean_mute and renders overlays!");
                g_host_data.toast_active = 0u; g_host_data.toast_pending = 0u;
                /* MONITOR_OFF (6) still suppresses all overlays cleanly */
                g_mock_telem.disp_mode = XPAN_DISP_MON_OFF;
                (void)xpan_hook_draw_fb(fake_gfxeng);
                CHECK(g_host_data.had_status_pill == 0u && g_host_data.had_telem_pro == 0u &&
                      g_host_data.had_vitals_hud == 0u && g_host_data.had_audio_hud == 0u &&
                      g_host_data.had_ghost_hud == 0u && g_host_data.had_fcrk_hud == 0u,
                      "W33.2 MONITOR_OFF (6) cleanly suppresses all Cinema Lab overlays!");
                g_active_sid = 0u; g_mock_telem.disp_mode = 0u;

                /* Swipe Left -> swipe_clean_mute = 0 restores all active overlays immediately! */
                g_sysmode = 3u; g_host_data.swipe_clean_mute = 0u;
                g_fcrk_hud.active = 1; g_fcrk_hud.prog_pct = 0xFFFFFFFFu;
                CHECK(xpan_hook_draw_fb(fake_gfxeng) == 1u &&
                      g_host_data.had_fg_drawn == 1u && g_host_data.had_telem_pro == 1u &&
                      g_host_data.had_astro_hud == 1u && g_host_data.had_ffx_hud == 1u &&
                      g_host_data.had_ghost_hud == 1u && g_host_data.had_audio_hud == 1u &&
                      g_host_data.had_vitals_hud == 1u && g_host_data.had_fiz_hud == 1u &&
                      g_host_data.had_rec_tally == 1u && g_host_data.had_fcrk_hud == 1u,
                      "W32.3 Swipe Left restore brings ALL 10 Cinema Lab overlays back immediately!");

                /* (e) Manual Menu Cinema HUD change resets swipe_clean_mute == 0! */
                g_host_data.swipe_clean_mute = 1u;
                CHECK(hud_commit(HUD_ALIASES[XPAN_HUD_ACTIVE_MODS]) == 1u &&
                      g_host_data.swipe_clean_mute == 0u && g_host_data.hud_mode == XPAN_HUD_ACTIVE_MODS,
                      "W32.3 Menu Cinema HUD commit cleanly resets swipe_clean_mute = 0!");

                /* Clean teardown */
                g_fg_present = 0; g_mock_astro_armed = 0; g_mock_ffx_armed = 0; g_mock_ghost_armed = 0;
                g_mock_audio_armed = 0; g_mock_vitals_armed = 0; g_mock_fiz_armed = 0; g_mock_rec_active = 0u;
                g_fcrk_hud.active = 0; memset(g_peers, 0, sizeof(g_peers));
                g_host_data.toast_active = 0u; g_host_data.toast_pending = 0u;
                memset(&g_mock_telem, 0, sizeof(g_mock_telem));
                g_mock_telem.imager_temp_c = XPAN_TEMP_INVALID; g_mock_telem.board_temp_c = XPAN_TEMP_INVALID;
                (void)xpan_hook_draw_fb(fake_gfxeng);
                (void)xpan_hook_draw_fb(fake_gfxeng);
                CHECK(g_host_data.clear_ticks == 0u, "W32.3 clean teardown 0 residual ticks");

                /* 21. WAVE 33 FOUR NEW OFFBITMAP PEER COMPOSITORS ('UHDR', 'IBIS', 'UXER', 'ARCD') */
                g_host_data.uhdr_draws = 0u; g_host_data.ibis_draws = 0u;
                g_host_data.uxer_draws = 0u; g_host_data.arcade_draws = 0u;
                g_host_data.w33_peer_draws = 0u;
                g_mock_uhdr_paints = 0u; g_mock_ibis_paints = 0u; g_mock_uxer_paints = 0u; g_mock_arcade_paints = 0u;

                /* 21a. Playback (sm==4, sid==54): UHDR + UXER ALWAYS draw even with swipe_clean_mute==1 & HUD=Off! */
                g_sysmode = 4u; g_active_sid = 54u;
                g_host_data.swipe_clean_mute = 1u; g_host_data.hud_mode = XPAN_HUD_OFF;
                g_mock_uhdr_pb = 1; g_mock_uxer_pb = 1;
                memset(g_fb16[0], 0, 640u * 480u * sizeof(u16));
                CHECK(xpan_hook_draw_fb(fake_gfxeng) == 1u &&
                      g_host_data.had_uhdr_hud == 1u && g_host_data.uhdr_draws == 1u &&
                      g_host_data.had_uxer_hud == 1u && g_host_data.uxer_draws == 1u &&
                      g_fb16[0][60u * 640u + 540u] == 0xFD4Fu && g_fb16[0][360u * 640u + 500u] == 0x4CEFu,
                      "W33 Playback (sm==4): UHDR + UXER badges draw even with swipe_clean_mute==1 & HUD=Off!");
                g_active_sid = 0x2e1u;
                (void)xpan_hook_draw_fb(fake_gfxeng);
                CHECK(g_host_data.had_uhdr_hud == 0u && g_host_data.had_uxer_hud == 0u && g_host_data.clear_ticks == 1u,
                      "W33 Playback Menu (0x2e1): suppresses UHDR + UXER badges and triggers 2-FB clean wipe!");
                (void)xpan_hook_draw_fb(fake_gfxeng);
                CHECK(g_host_data.clear_ticks == 0u, "W33 Playback 2-FB wipe finishes cleanly");
                g_mock_uhdr_pb = 0; g_mock_uxer_pb = 0;
                g_host_data.swipe_clean_mute = 0u; g_host_data.hud_mode = XPAN_HUD_ACTIVE_MODS;

                /* 21b. Shooting LiveView: IBIS + UXER + UHDR active status -> draw & publish swipe_has_overlays==1! */
                g_sysmode = 2u; g_active_sid = 0u;
                g_host_data.swipe_has_overlays = 0u;
                g_mock_ibis_armed = 1; g_mock_uxer_shoot = 1; g_mock_uhdr_shoot = 1;
                memset(g_fb16[0], 0, 640u * 480u * sizeof(u16));
                CHECK(xpan_hook_draw_fb(fake_gfxeng) == 1u &&
                      g_host_data.had_ibis_hud == 1u && g_host_data.ibis_draws == 1u &&
                      g_host_data.had_uxer_hud == 1u && g_host_data.uxer_draws == 2u &&
                      g_host_data.had_uhdr_hud == 1u && g_host_data.uhdr_draws == 2u &&
                      g_host_data.swipe_has_overlays == 1u &&
                      g_fb16[0][120u * 640u + 560u] == 0x2E7Fu && g_fb16[0][360u * 640u + 500u] == 0x4CEFu &&
                      g_fb16[0][60u * 640u + 540u] == 0xFD4Fu,
                      "W33 Shooting: IBIS + UXER + UHDR draw cleanly and publish swipe_has_overlays==1!");
                g_host_data.swipe_clean_mute = 1u;
                memset(g_fb16[0], 0, 640u * 480u * sizeof(u16));
                /* paint_mock_hud_widgets paints 0xFFFF at (50,16) — True Clean Glass Wipe MUST zero it to 0x0000! */
                CHECK(xpan_hook_draw_fb(fake_gfxeng) == 1u &&
                      g_host_data.had_ibis_hud == 0u && g_host_data.had_uxer_hud == 0u &&
                      g_host_data.had_uhdr_hud == 0u &&
                      g_fb16[0][16u * 640u + 50u] == 0x0000u &&
                      g_fb16[0][120u * 640u + 560u] == 0x0000u &&
                      g_fb16[0][360u * 640u + 500u] == 0x0000u &&
                      (g_host_data.last_bar_h & XPAN_CLEAN_WIPE_BIT) != 0u,
                      "W41 True Clean Glass Wipe: swipe_clean_mute==1 mutes IBIS+UXER+UHDR AND zeroes 100% of Sony LiveView OffBitmap!");

                /* W41b: Explicit NATV modal card + 1.4s swipe toast + Slate + P0 warning paint cleanly ON TOP of wiped glass! */
                g_mock_uxer_natv_card = 1;
                g_mock_slate_armed = 1;
                CHECK(xpan_hook_draw_fb(fake_gfxeng) == 1u &&
                      g_host_data.had_uxer_hud == 1u && g_host_data.had_slate_card == 1u &&
                      g_fb16[0][16u * 640u + 50u] == 0x0000u &&
                      g_fb16[0][360u * 640u + 500u] == 0x4CEFu &&
                      g_fb16[0][100u * 640u + 100u] == 0xFFFFu,
                      "W41 Clean Glass: explicit NATV modal card + Slate paint crisply ON TOP of zeroed Sony HUD!");
                g_mock_uxer_natv_card = 0;

                /* W41c: EVF ABGR8888 (fmt==2) 100% Clean Glass Wipe! */
                g_fb_fmt = 2u; g_fb_w = 1024u; g_fb_h = 768u; g_fb_rowpx = 1024u;
                g_active_sid = 1u; /* EVF LiveView */
                g_fb32[0][16u * 1024u + 50u] = 0xFFFFFFFFu;
                g_fb32[0][700u * 1024u + 900u] = 0xFF112233u;
                CHECK(xpan_hook_draw_fb(fake_gfxeng) == 1u &&
                      g_fb32[0][16u * 1024u + 50u] == 0x00000000u &&
                      g_fb32[0][700u * 1024u + 900u] == 0x00000000u,
                      "W41 Clean Glass EVF (fmt==2 ABGR8888): 100% of OffBitmap zeroed!");
                g_fb_fmt = 1u; g_fb_w = 640u; g_fb_h = 480u; g_fb_rowpx = 640u;

                /* W41d: Menu (0x2e1) / Fn (0xc5) / Caution (0x31a) / Playback (sm==4) NEVER wipe! */
                g_active_sid = 0x2e1u;
                g_fb16[0][16u * 640u + 50u] = 0x0000u;
                (void)xpan_hook_draw_fb(fake_gfxeng);
                CHECK(g_fb16[0][16u * 640u + 50u] == 0xFFFFu &&
                      (g_host_data.last_bar_h & XPAN_CLEAN_WIPE_BIT) == 0u &&
                      g_host_data.clear_ticks == 1u,
                      "W41 Safety: Menu (0x2e1) NEVER wipes OffBitmap & arms clear_ticks=2 restore!");
                (void)xpan_hook_draw_fb(fake_gfxeng);
                CHECK(g_host_data.clear_ticks == 0u, "W41 Menu restore finishes cleanly");

                /* W41e: Return to LiveView clean wipe, then restore swipe_clean_mute -> 0 arms clear_ticks=2! */
                g_active_sid = 0u;
                g_mock_ibis_armed = 0; g_mock_uxer_shoot = 0; g_mock_uhdr_shoot = 0;
                CHECK(xpan_hook_draw_fb(fake_gfxeng) == 1u &&
                      g_fb16[0][16u * 640u + 50u] == 0x0000u &&
                      (g_host_data.last_bar_h & XPAN_CLEAN_WIPE_BIT) != 0u,
                      "W41 Pure-stock Clean Glass Wipe (0 overlays!) still zeroes 100% of Sony LiveView HUD!");
                g_host_data.swipe_clean_mute = 0u;
                (void)xpan_hook_draw_fb(fake_gfxeng);
                CHECK(g_fb16[0][16u * 640u + 50u] == 0xFFFFu && g_host_data.clear_ticks == 1u,
                      "W41 Clean Glass Restore (swipe_mute -> 0): sets clear_ticks=2 & restores Sony HUD!");
                (void)xpan_hook_draw_fb(fake_gfxeng);
                CHECK(g_host_data.clear_ticks == 0u, "W41 Clean Glass Restore 2-FB repaint complete!");

                /* W41f: HUD=Off still probes XPAN_OB_UXER so explicit NATV modal card works! */
                g_host_data.hud_mode = XPAN_HUD_OFF;
                g_mock_uxer_natv_card = 1;
                memset(g_fb16[0], 0, 640u * 480u * sizeof(u16));
                CHECK(xpan_hook_draw_fb(fake_gfxeng) == 1u && g_host_data.had_uxer_hud == 1u &&
                      g_fb16[0][360u * 640u + 500u] == 0x4CEFu,
                      "W41 HUD=Off: explicit NATV modal card renders cleanly via XPAN_OB_UXER!");
                g_mock_uxer_natv_card = 0;
                g_host_data.hud_mode = XPAN_HUD_ACTIVE_MODS;
                (void)xpan_hook_draw_fb(fake_gfxeng);
                (void)xpan_hook_draw_fb(fake_gfxeng);

                /* 21c. Opt-in Camera Arcade ('ARCD'): yields floating Cinema HUD tags cleanly & wipes 2-FB on exit! */
                g_sysmode = 3u; g_active_sid = 0u;
                g_peers[XPAN_PEER_OG].present = 1; g_peers[XPAN_PEER_OG].last = 1u;
                g_mock_audio_armed = 1; g_mock_arcade_armed = 1;
                memset(g_fb16[0], 0, 640u * 480u * sizeof(u16));
                CHECK(xpan_hook_draw_fb(fake_gfxeng) == 1u &&
                      g_host_data.had_arcade_hud == 1u && g_host_data.arcade_draws == 1u &&
                      g_host_data.had_status_pill == 0u && g_host_data.had_audio_hud == 0u &&
                      g_host_data.had_ibis_hud == 0u && g_host_data.had_uxer_hud == 0u &&
                      g_fb16[0][240u * 640u + 320u] == 0x0F0Fu,
                      "W33 Arcade: renders unobstructed and yields floating Cinema HUD tags + peers cleanly!");
                g_mock_rec_active = 1u;
                CHECK(xpan_hook_draw_fb(fake_gfxeng) == 1u &&
                      g_host_data.had_arcade_hud == 0u && g_host_data.had_rec_tally == 1u &&
                      g_host_data.had_audio_hud == 1u,
                      "W33 Arcade REC guard: yields immediately when REC starts!");
                g_mock_rec_active = 0u;
                CHECK(xpan_hook_draw_fb(fake_gfxeng) == 1u && g_host_data.had_arcade_hud == 1u,
                      "W33 Arcade re-active");
                g_mock_arcade_armed = 0; g_mock_audio_armed = 0; g_mock_ibis_armed = 0;
                g_mock_uxer_shoot = 0; g_mock_uhdr_shoot = 0; memset(g_peers, 0, sizeof(g_peers));
                (void)xpan_hook_draw_fb(fake_gfxeng);
                CHECK(g_host_data.had_arcade_hud == 0u && g_host_data.clear_ticks == 1u,
                      "W33 Arcade exit: clears had_arcade_hud and triggers 2-FB clean wipe!");
                (void)xpan_hook_draw_fb(fake_gfxeng);
                CHECK(g_host_data.clear_ticks == 0u && g_host_data.w33_peer_draws >= 7u,
                      "W33 Arcade exit: 2-FB wipe finishes cleanly and w33_peer_draws tracked!");
            }

                /* 22. Wave 35: Full Custom Crop Parity (9 Ratios), Pillarbox/Letterbox Live Mask,
                 *     cp_wake_heal safety, Adobe crs: XMP Sidecar + EXIF Film-Roll Tag, Strict 0-NAND Fsys! */
                {
                    /* 22a. Row 2 compact cycling across ALL 8 Row-2 ratios + wrap-around */
                    g_sysmode = 2u; g_active_sid = 0u;
                    CHECK(xpan_commit(1531u) == 1u && g_host_data.crop_ratio == XPAN_CROP_OFF &&
                          g_host_data.mode == XPAN_MODE_OFF && xpan_get() == 0u,
                          "W35 reset to Off before Custom Crop cycle");
                    CHECK(xpan_commit(1532u) == 1u && g_host_data.crop_ratio == XPAN_CROP_65_24 &&
                          g_host_data.mode == XPAN_MODE_65_24 && xpan_get() == 1u &&
                          g_host_data.cp_raw == XPAN_WORD_65_24,
                          "W35 Row 1 -> 65:24 XPAN CP HW");
                    CHECK(xpan_commit(1532u) == 1u && g_host_data.crop_ratio == XPAN_CROP_65_24,
                          "W35 Row 1 re-click stays 65:24 XPAN");

                    static const u32 exp_cycle[9] = {
                        XPAN_CROP_235_1, XPAN_CROP_240_1, XPAN_CROP_16_9,
                        XPAN_CROP_1_1, XPAN_CROP_4_5, XPAN_CROP_9_16,
                        XPAN_CROP_5_4, XPAN_CROP_7_6, XPAN_CROP_235_1
                    };
                    for (u32 ci = 0u; ci < 9u; ci++) {
                        u32 want = exp_cycle[ci];
                        u32 want_cp_mode = (want == XPAN_CROP_235_1) ? XPAN_MODE_235_1 : XPAN_MODE_OFF;
                        u32 want_cp_word = (want == XPAN_CROP_235_1) ? XPAN_WORD_235_1 : XPAN_WORD_OFF;
                        CHECK(xpan_commit(1533u) == 1u &&
                              g_host_data.crop_ratio == want &&
                              xpan_get() == XPAN_MODE_235_1 &&
                              g_host_data.mode == want_cp_mode &&
                              g_host_data.cp_raw == want_cp_word,
                              "W35 Row 2 cycle: exact crop_ratio, xpan_get()==2, cp_wake_heal mode safety!");

                        /* Verify Zone A pill tag & LCD + EVF bar geometry for every ratio */
                        u32 bh_lcd = 0u, bw_lcd = 0u, bh_evf = 0u, bw_evf = 0u;
                        xpan_calc_crop_bars(640u, 480u, 3u, 2u, want, &bh_lcd, &bw_lcd);
                        xpan_calc_crop_bars(1024u, 768u, 4u, 3u, want, &bh_evf, &bw_evf);
                        if (xpan_crop_spec_at(want)->is_vertical == 0u) {
                            CHECK(bh_lcd > 0u && bw_lcd == 0u && bh_evf > 0u && bw_evf == 0u,
                                  "W35 horizontal ratio produces symmetric letterbox bars on LCD & EVF");
                        } else {
                            CHECK(bw_lcd > 0u && bh_lcd == 0u && bw_evf > 0u && bh_evf == 0u,
                                  "W35 vertical/MF/LF ratio produces symmetric pillarbox bars on LCD & EVF");
                        }

                        /* Render LiveView frame on 640x480 RGBA4444 (paint_mock_hud_widgets paints 0xFFFFu at (50, 16)) */
                        memset(g_fb16[0], 0, 640u * 480u * sizeof(u16));
                        g_host_data.toast_active = 0u; g_host_data.toast_pending = 0u;
                        CHECK(xpan_hook_draw_fb(fake_gfxeng) == 1u && g_host_data.had_bars_drawn == 1u,
                              "W35 LiveView renders framing bars for active custom ratio");
                        CHECK(g_fb16[0][16u * 640u + 50u] == 0xFFFFu,
                              "W35 HUD pixel preserved 100% under letterbox/pillarbox bar!");
                        if (bw_lcd > 0u) {
                            CHECK(g_fb16[0][240u * 640u + 0u] == XPAN_RGBA4444_BLACK &&
                                  g_fb16[0][240u * 640u + (bw_lcd - 1u)] == XPAN_RGBA4444_GUIDE &&
                                  g_fb16[0][240u * 640u + (640u - bw_lcd)] == XPAN_RGBA4444_GUIDE &&
                                  g_fb16[0][240u * 640u + 320u] == 0x0000u,
                                  "W35 pillarbox renders exact black bar + 1px hairline + untouched center!");
                            /* Strict idempotency on second pass */
                            u16 snap_g = g_fb16[0][240u * 640u + (bw_lcd - 1u)];
                            xpan_paint_pillarbox_on_offbitmap(g_fb16[0], 640u, 480u, 640u, 1u, bw_lcd);
                            CHECK(g_fb16[0][240u * 640u + (bw_lcd - 1u)] == snap_g,
                                  "W35 pillarbox RGBA4444 is strictly idempotent");
                        }
                    }

                    /* 22b. Pillarbox ABGR8888 idempotency + exact 9:16 width check (640 -> active 240, bar_w=200) */
                    {
                        u32 bh = 0u, bw = 0u;
                        xpan_calc_crop_bars(640u, 480u, 3u, 2u, XPAN_CROP_9_16, &bh, &bw);
                        CHECK(bh == 0u && bw == 200u, "W35 9:16 on 640x480 LCD -> exact bar_w == 200 px");
                        xpan_calc_crop_bars(640u, 480u, 3u, 2u, XPAN_CROP_1_1, &bh, &bw);
                        CHECK(bh == 0u && bw == 107u, "W35 1:1 on 640x480 LCD -> exact bar_w == 107 px");
                        memset(g_fb32[0], 0, 640u * 480u * sizeof(u32));
                        g_fb32[0][200u * 640u + 5u] = 0xFFFFFFFFu;
                        xpan_paint_pillarbox_on_offbitmap(g_fb32[0], 640u, 480u, 640u, 2u, 200u);
                        CHECK(g_fb32[0][200u * 640u + 0u] == XPAN_ABGR8888_BLACK &&
                              g_fb32[0][200u * 640u + 5u] == 0xFFFFFFFFu &&
                              g_fb32[0][200u * 640u + 199u] == XPAN_ABGR8888_GUIDE &&
                              g_fb32[0][200u * 640u + 440u] == XPAN_ABGR8888_GUIDE &&
                              g_fb32[0][200u * 640u + 320u] == 0u,
                              "W35 pillarbox ABGR8888 exact black/guide/HUD preservation");
                    }

                    /* 22c. Non-Destructive Adobe crs: XMP Sidecar + EXIF Film-Roll Tag across all 9 ratios */
                    for (u32 r = 1u; r < XPAN_CROP_COUNT; r++) {
                        u32 t = 0u, l = 0u, b = 0u, ri = 0u;
                        CHECK(xpan_calc_crop_xmp_rect_ppm(r, &t, &l, &b, &ri) == 1 &&
                              t < b && l < ri && b <= 1000000u && ri <= 1000000u &&
                              (t + b) == 1000000u && (l + ri) == 1000000u,
                              "W35 XMP crop rect symmetric & normalized [0..1,000,000]");
                        char xml[1536];
                        u32 xlen = xpan_format_xmp_sidecar(xml, sizeof(xml), r, "KODAK PORTRA 400");
                        CHECK(xlen > 400u && xlen < sizeof(xml) - 1u &&
                              strstr(xml, "crs:HasCrop=\"True\"") != NULL &&
                              strstr(xml, "crs:HasSettings=\"True\"") != NULL &&
                              strstr(xml, "crs:CropTop=\"") != NULL &&
                              strstr(xml, "crs:CropLeft=\"") != NULL &&
                              strstr(xml, "crs:CropBottom=\"") != NULL &&
                              strstr(xml, "crs:CropRight=\"") != NULL &&
                              strstr(xml, "exif:UserComment=\"Crop=") != NULL &&
                              strstr(xml, "FilmRoll=KODAK PORTRA 400") != NULL &&
                              strstr(xml, xpan_crop_spec_at(r)->name) != NULL,
                              "W35 XMP sidecar contains valid crs: crop + EXIF Film-Roll tag");
                    }
                    {
                        /* Exact normalized coordinates check for 4:5 (w_frac=8/15 -> left=0.233333, right=0.766667) */
                        char xml[1536];
                        u32 xlen = xpan_format_xmp_sidecar(xml, sizeof(xml), XPAN_CROP_4_5, "FUJI CLASSIC CHROME");
                        CHECK(xlen > 400u &&
                              strstr(xml, "crs:CropTop=\"0.000000\"") != NULL &&
                              strstr(xml, "crs:CropBottom=\"1.000000\"") != NULL &&
                              strstr(xml, "crs:CropLeft=\"0.233333\"") != NULL &&
                              strstr(xml, "crs:CropRight=\"0.766667\"") != NULL &&
                              strstr(xml, "FUJI CLASSIC CHROME") != NULL,
                              "W35 4:5 XMP exact normalized rect + Fuji Classic Chrome EXIF tag");
                        /* Off ratio refuses to emit XMP */
                        CHECK(xpan_format_xmp_sidecar(xml, sizeof(xml), XPAN_CROP_OFF, "TEST") == 0u,
                              "W35 Off ratio emits 0-byte XMP");
                    }

                    /* 22d. Strict 0-NAND Ver. 2.01 libInfraFsys.so validation helpers */
                    {
                        CHECK(xpan_fsys_validate_drive('e', 0, (1u << ('E' - 'A'))) == 'E',
                              "W35 Fsys drive validation accepts mounted /dev/mmca");
                        CHECK(xpan_fsys_validate_drive(0, 'F', (1u << ('F' - 'A'))) == 'F',
                              "W35 Fsys drive validation accepts mounted /dev/mmcb");
                        CHECK(xpan_fsys_validate_drive('E', 0, 0u) == 0,
                              "W35 Fsys drive fails CLOSED when mount mask bit is 0");
                        CHECK(xpan_fsys_validate_drive(0, 0, 0xFFFFFFFFu) == 0,
                              "W35 Fsys drive fails CLOSED when neither mmca/mmcb returned a drive (0 NAND!)");
                        const char *bn = xpan_fsys_basename_only("E:/DCIM/100MSDCF/DSC01234.xmp");
                        CHECK(bn != NULL && strcmp(bn, "DSC01234.xmp") == 0,
                              "W35 Fsys_Rename extracts strictly basename-only target");
                        CHECK(xpan_fsys_basename_only("E:/DCIM/") == NULL &&
                              xpan_fsys_basename_only("E:DSC01234.xmp") == NULL,
                              "W35 Fsys_Rename rejects trailing slash or drive prefix");
                        char xmp_p[96];
                        CHECK(xpan_arw_to_xmp_path("E:/DCIM/100MSDCF/DSC00042.ARW", xmp_p, sizeof(xmp_p)) == 1 &&
                              strcmp(xmp_p, "E:/DCIM/100MSDCF/DSC00042.xmp") == 0,
                              "W35 ARW -> non-destructive .xmp sidecar path derivation");
                        CHECK(xpan_arw_to_xmp_path("E:/DCIM/100MSDCF/DSC00042.JPG", xmp_p, sizeof(xmp_p)) == 0,
                              "W35 non-ARW rejected cleanly by ARW->XMP helper");
                    }

                    /* 22e. Wave 38 Leica M11 Automatic Upright Perspective Metadata (IMU Pitch + Roll -> Lightroom XMP) */
                    {
                        /* (i) Roll normalization & [-10.0, +10.0] deg clamping (landscape + portrait cardinals) */
                        CHECK(xpan_upright_rotate_d10(0) == 0,       "W38 level roll 0.0 -> 0.0 deg");
                        CHECK(xpan_upright_rotate_d10(25) == -25,    "W38 +2.5 deg CW roll -> -2.5 deg CCW level");
                        CHECK(xpan_upright_rotate_d10(-34) == 34,    "W38 -3.4 deg CCW roll -> +3.4 deg CW level");
                        CHECK(xpan_upright_rotate_d10(150) == -100,  "W38 +15.0 deg roll clamps safely to -10.0 deg");
                        CHECK(xpan_upright_rotate_d10(-180) == 100,  "W38 -18.0 deg roll clamps safely to +10.0 deg");
                        CHECK(xpan_upright_rotate_d10(915) == -15,   "W38 portrait +91.5 deg folds to -1.5 deg level");
                        CHECK(xpan_upright_rotate_d10(-880) == -20,  "W38 portrait -88.0 deg folds to -2.0 deg level");

                        /* (ii) Pitch + Focal-Length pure-integer projective Vertical perspective math [-100..+100] */
                        CHECK(xpan_upright_vertical(0, 35u) == 0,    "W38 zero pitch -> 0 Vertical");
                        int v24_up = xpan_upright_vertical(150, 24u);  /* +15.0 deg tilt up @ 24mm */
                        int v24_dn = xpan_upright_vertical(-150, 24u); /* -15.0 deg tilt down @ 24mm */
                        int v16_up = xpan_upright_vertical(150, 16u);  /* +15.0 deg @ 16mm wide */
                        int v50_up = xpan_upright_vertical(150, 50u);  /* +15.0 deg @ 50mm normal */
                        int v0_def = xpan_upright_vertical(150, 0u);   /* 0mm fallback -> 35mm */
                        int v35_up = xpan_upright_vertical(150, 35u);
                        CHECK(v24_up <= -35 && v24_up >= -45 && v24_dn == -v24_up,
                              "W38 +15 deg @ 24mm gives symmetric architectural Vertical (~ -40 / +40)");
                        CHECK(v16_up < v24_up && v24_up < v35_up && v35_up < v50_up && v50_up < 0,
                              "W38 wider focal length yields strictly stronger Vertical perspective correction");
                        CHECK(v0_def == v35_up, "W38 focal_35mm==0 cleanly defaults to 35mm");
                        CHECK(xpan_upright_vertical(450, 16u) == -100 &&
                              xpan_upright_vertical(-450, 16u) == 100,
                              "W38 extreme tilt clamps strictly to [-100..+100]");

                        /* (iii) Full XMP XML formatting with ALL 9 custom crops + Leica M11 Upright tags */
                        char xbuf[1536];
                        for (u32 r = 1u; r < XPAN_CROP_COUNT; r++) {
                            u32 n = xpan_format_xmp_sidecar_upright(xbuf, sizeof(xbuf), r, "KODAK PORTRA 400",
                                                                    150, -25, 24u, 1);
                            CHECK(n > 650u && n < sizeof(xbuf) - 1u &&
                                  strstr(xbuf, "xmlns:aux=\"http://ns.adobe.com/exif/1.0/aux/\"") != NULL &&
                                  strstr(xbuf, "crs:HasCrop=\"True\"") != NULL &&
                                  strstr(xbuf, "crs:UprightVersion=\"151388160\"") != NULL &&
                                  strstr(xbuf, "crs:UprightTransformCount=\"6\"") != NULL &&
                                  strstr(xbuf, "crs:PerspectiveRotate=\"2.5\"") != NULL &&
                                  strstr(xbuf, "crs:PerspectiveVertical=\"-40\"") != NULL &&
                                  strstr(xbuf, "crs:UprightFocalLength35mm=\"24\"") != NULL &&
                                  strstr(xbuf, "exif:CameraElevationAngle=\"15.0\"") != NULL &&
                                  strstr(xbuf, "aux:CameraPitchDeg=\"15.0\"") != NULL &&
                                  strstr(xbuf, "aux:CameraRollDeg=\"-2.5\"") != NULL &&
                                  strstr(xbuf, xpan_crop_spec_at(r)->name) != NULL,
                                  "W38 Upright+Crop XMP sidecar valid across all 9 custom crop ratios");
                        }

                        /* (iv) Negative pitch + positive roll + 3:2 Full Frame (crop_idx==0, has_imu==1) */
                        u32 n_ff = xpan_format_xmp_sidecar_upright(xbuf, sizeof(xbuf), XPAN_CROP_OFF, "FUJI PROVIA 100F",
                                                                   -125, 135, 50u, 1);
                        CHECK(n_ff > 500u && n_ff < sizeof(xbuf) - 1u &&
                              strstr(xbuf, "crs:HasSettings=\"True\"") != NULL &&
                              strstr(xbuf, "crs:HasCrop=\"False\"") != NULL &&
                              strstr(xbuf, "crs:PerspectiveRotate=\"-10.0\"") != NULL &&
                              strstr(xbuf, "crs:UprightFocalLength35mm=\"50\"") != NULL &&
                              strstr(xbuf, "exif:CameraElevationAngle=\"-12.5\"") != NULL &&
                              strstr(xbuf, "aux:CameraPitchDeg=\"-12.5\"") != NULL &&
                              strstr(xbuf, "aux:CameraRollDeg=\"13.5\"") != NULL,
                              "W38 Full-Frame (Off crop) Upright XMP emits clamped roll & negative pitch");

                        /* (v) Off crop + no IMU emits 0 bytes; active crop + no IMU omits Upright tags cleanly */
                        CHECK(xpan_format_xmp_sidecar_upright(xbuf, sizeof(xbuf), XPAN_CROP_OFF, "TEST", 0, 0, 35u, 0) == 0u,
                              "W38 Off crop + no IMU emits 0-byte XMP");
                        u32 n_noimu = xpan_format_xmp_sidecar_upright(xbuf, sizeof(xbuf), XPAN_CROP_65_24, "SONY STOCK",
                                                                      100, 20, 35u, 0);
                        CHECK(n_noimu > 400u && strstr(xbuf, "crs:HasCrop=\"True\"") != NULL &&
                              strstr(xbuf, "crs:UprightVersion") == NULL,
                              "W38 has_imu==0 preserves pure crop XMP without Upright tags");

                        /* (vi) Ver. 2.01 raw IMU whole-deg normalization ([0..359] roll, signed pitch, PRM 0x02D1) & 0.1mm focal! */
                        {
                            int pd10 = 0, rd10 = 0; u32 f35 = 0u;
                            /* 24.0mm FF (raw=240), roll=357 deg (-3 deg), pitch=+15 deg */
                            CHECK(xpan_normalize_imu_and_focal(15, 357, 0u, 240u, 0u, &pd10, &rd10, &f35) == 1 &&
                                  pd10 == 150 && rd10 == -30 && f35 == 24u,
                                  "W38 PRM 0x0F92 roll=357 -> -3.0 deg, 0x0F93 pitch=+15 -> +15.0 deg, focal 240 -> 24mm");
                            /* 35.0mm FF (raw=350), portrait roll=270 (-90 deg) */
                            CHECK(xpan_normalize_imu_and_focal(-8, 270, 0u, 350u, 0u, &pd10, &rd10, &f35) == 1 &&
                                  pd10 == -80 && rd10 == -900 && f35 == 35u,
                                  "W38 roll=270 -> -90.0 deg portrait, pitch=-8 -> -8.0 deg, focal 350 -> 35mm");
                            /* 300.0mm telephoto (raw=3000) + APS-C 1.5x (240 -> 36mm, 350 -> 53mm) */
                            CHECK(xpan_normalize_imu_and_focal(5, 181, 0u, 3000u, 0u, &pd10, &rd10, &f35) == 1 &&
                                  pd10 == 50 && rd10 == -1790 && f35 == 300u,
                                  "W38 300mm lens (raw=3000 -> 300mm) & roll=181 -> -179.0 deg");
                            CHECK(xpan_normalize_imu_and_focal(10, 92, 0u, 240u, 1u, &pd10, &rd10, &f35) == 1 &&
                                  pd10 == 100 && rd10 == 920 && f35 == 36u,
                                  "W38 APS-C 24mm (raw=240) -> 36mm equiv & roll=92 -> +92.0 deg");
                            CHECK(xpan_normalize_imu_and_focal(0, 0, 0u, 0u, 0u, &pd10, &rd10, &f35) == 1 &&
                                  pd10 == 0 && rd10 == 0 && f35 == 35u,
                                  "W38 manual lens raw_focal=0 defaults to 35mm");
                            /* PRM 0x02D1 imu_inv != 0 or out-of-range raw angles strictly rejected */
                            CHECK(xpan_normalize_imu_and_focal(10, 5, 1u, 240u, 0u, &pd10, &rd10, &f35) == 0 &&
                                  xpan_normalize_imu_and_focal(181, 0, 0u, 240u, 0u, &pd10, &rd10, &f35) == 0 &&
                                  xpan_normalize_imu_and_focal(0, 360, 0u, 240u, 0u, &pd10, &rd10, &f35) == 0,
                                  "W38 PRM 0x02D1 invalid flag & out-of-range IMU angles rejected cleanly");
                            /* Full end-to-end Ver. 2.01 raw -> XMP round-trip (24mm, pitch=+15, roll=357 -> rot=+3.0, vert=-40) */
                            CHECK(xpan_normalize_imu_and_focal(15, 357, 0u, 240u, 0u, &pd10, &rd10, &f35) == 1, "W38 round-trip normalize ok");
                            u32 n_rt = xpan_format_xmp_sidecar_upright(xbuf, sizeof(xbuf), XPAN_CROP_65_24, "KODAK PORTRA 400",
                                                                       pd10, rd10, f35, 1);
                            CHECK(n_rt > 650u &&
                                  strstr(xbuf, "crs:PerspectiveRotate=\"3.0\"") != NULL &&
                                  strstr(xbuf, "crs:PerspectiveVertical=\"-40\"") != NULL &&
                                  strstr(xbuf, "crs:UprightFocalLength35mm=\"24\"") != NULL &&
                                  strstr(xbuf, "aux:CameraPitchDeg=\"15.0\"") != NULL &&
                                  strstr(xbuf, "aux:CameraRollDeg=\"-3.0\"") != NULL,
                                  "W38 end-to-end Ver. 2.01 raw IMU+0.1mm focal -> Lightroom Upright XMP exact");
                        }

                        /* (vii) Verify Ver. 2.01 real appFw.so IMU Roll (0x0287A598), Pitch (0x0287A5C0) & Invalid (0x02861BFC) */
                        CHECK(APPFW_GETTER_ROLL == 0x287A598UL && APPFW_ROLL_OFF == 0x7E82758UL &&
                              APPFW_GETTER_PITCH == 0x287A5C0UL && APPFW_PITCH_OFF == 0x7E82778UL &&
                              APPFW_GETTER_IMU_INV == 0x2861BFCUL && APPFW_IMU_INV_OFF == 0x7E66A50UL &&
                              memcmp(g_appfw_img + APPFW_GETTER_ROLL,    G_ROLL,    sizeof(G_ROLL))    == 0 &&
                              memcmp(g_appfw_img + APPFW_GETTER_PITCH,   G_PITCH,   sizeof(G_PITCH))   == 0 &&
                              memcmp(g_appfw_img + APPFW_GETTER_IMU_INV, G_IMU_INV, sizeof(G_IMU_INV)) == 0,
                              "W38 Ver. 2.01 appFw.so IMU Roll/Pitch/Invalid getter prologues verified bit-exact");
                    }

                    /* Return cleanly to Off and verify bit-exact CP restoration */
                    CHECK(xpan_commit(1531u) == 1u && g_host_data.crop_ratio == XPAN_CROP_OFF &&
                          memcmp(g_cp_img, g_cp_baseline, MOCK_CP_BYTES) == 0,
                          "W35 return to Off restores CP bit-for-bit");
                }
        }
    }

    /* 24. Wave 39: Leica-Clean UTF-8 Middot Typography & Prefix-Deduplicated Banner Verification */
    {
        u32 pos = 0u;
        CHECK(xpan_next_glyph("\xC2\xB7", &pos) == 43u && pos == 2u,
              "W39 UTF-8 middot C2 B7 decodes to XPAN_FONT_5X7[43] in 2 bytes");
        CHECK(xpan_count_glyphs("LOOK \xC2\xB7 SONY FL FILM", 47u) == 19u,
              "W39 xpan_count_glyphs counts UTF-8 middot as 1 display glyph");

        u32 acc = 0u;
        const char *pfx = 0, *rhs = 0;
        const char *m_cl = xpan_cl_stock_banner(0u, 5u, &acc, &pfx);
        CHECK(pfx != NULL && strcmp(pfx, "LOOK") == 0 && m_cl != NULL && strcmp(m_cl, "SONY FL FILM") == 0,
              "W39 Sony Creative Look banner separates prefix LOOK cleanly");
        xpan_qev_join(&g_host_data, pfx, m_cl, acc);
        CHECK(strcmp((const char *)g_host_data.active_toast_text, "LOOK \xC2\xB7 SONY FL FILM") == 0 &&
              strchr((const char *)g_host_data.active_toast_text, '*') == NULL,
              "W39 LOOK toast uses UTF-8 middot and 0 ASCII asterisks");

        const char *m_dq0 = xpan_dsq_banner(0u, &pfx);
        CHECK(pfx != NULL && strcmp(pfx, "DE-SQUEEZE") == 0 && strcmp(m_dq0, "OFF") == 0,
              "W39 De-Squeeze Off separates prefix cleanly");
        const char *m_dq2 = xpan_dsq_banner(2u, &pfx);
        CHECK(pfx != NULL && strcmp(pfx, "ANAMORPHIC") == 0 && strcmp(m_dq2, "1.5X") == 0,
              "W39 Anamorphic 1.5X separates prefix cleanly");
        xpan_qev_join(&g_host_data, pfx, m_dq2, XPAN_ACCENT_CYAN);
        CHECK(strcmp((const char *)g_host_data.active_toast_text, "ANAMORPHIC \xC2\xB7 1.5X") == 0,
              "W39 Anamorphic toast emits ANAMORPHIC middot 1.5X");

        const char *m_og = xpan_og_banner(578u, 1u, &rhs);
        xpan_qev_join(&g_host_data, m_og, rhs, XPAN_ACCENT_CYAN);
        CHECK(strcmp((const char *)g_host_data.active_toast_text, "4K 3:2 \xC2\xB7 FLIP DIAL TO MOVIE") == 0,
              "W39 Open Gate 4K 3:2 toast emits clean UTF-8 middot");

        const char *m_sfx = xpan_sfx_banner(8u);
        xpan_qev_join(&g_host_data, "STILLS FX", m_sfx, XPAN_ACCENT_CYAN);
        CHECK(strcmp((const char *)g_host_data.active_toast_text, "STILLS FX \xC2\xB7 GALLERY FRAME") == 0,
              "W39 Stills FX toast emits clean UTF-8 middot");

        memset(g_fb16[0], 0, 640u * 480u * sizeof(u16));
        xpan_paint_toast_on_offbitmap(g_fb16[0], 640u, 480u, 640u, 1u,
                                      "SNAP FOCUS \xC2\xB7 2.5M", XPAN_ACCENT_TEAL, 400u, 1800u);
        u32 nz16 = 0u;
        for (u32 y = 48u; y < 72u; y++)
            for (u32 x = 112u; x < 528u; x++)
                if (g_fb16[0][y * 640u + x] != 0u) nz16++;
        CHECK(nz16 > 1000u, "W39 UTF-8 middot toast renders crisply on 640x480 RGBA4444 LCD");

        memset(g_fb32[0], 0, 1024u * 768u * sizeof(u32));
        xpan_paint_toast_on_offbitmap(g_fb32[0], 1024u, 768u, 1024u, 2u,
                                      "SNAP FOCUS \xC2\xB7 2.5M", XPAN_ACCENT_TEAL, 400u, 1800u);
        u32 nz32 = 0u;
        for (u32 y = 78u; y < 126u; y++)
            for (u32 x = 179u; x < 845u; x++)
                if (g_fb32[0][y * 1024u + x] != 0u) nz32++;
        CHECK(nz32 > 4000u, "W39 UTF-8 middot toast renders crisply on 1024x768 ABGR8888 EVF");
    }

    /* Wave 40 (#339): Ver. 2.01 libInfraFsys.so /dev/mmcaa MBR-SDHC/SDXC + 0-NAND fail-closed proofs */
    {
        g_w40_fsys_scenario = 1; g_w40_fsys_probes = 0u; g_w40_fsys_nand_probes = 0u;
        g_w40_fsys_mount_mask = (1u << ('A' - 'A'));
        CHECK(xpan_fsys_probe_sd_drive(w40_mock_gdl, w40_mock_gmd) == 'A' &&
              g_w40_fsys_probes == 4u && g_w40_fsys_nand_probes == 0u,
              "W40 /dev/mmca==0 & /dev/mmcaa=='A' resolves 'A' cleanly (0 NAND probes)");
        CHECK(xpan_fsys_probe_sd_drive(w40_mock_gdl, NULL) == 'A',
              "W40 optional Fsys_GetMountDrives==NULL still resolves /dev/mmcaa -> 'A'");
        g_w40_fsys_mount_mask = (1u << ('B' - 'A'));
        CHECK(xpan_fsys_probe_sd_drive(w40_mock_gdl, w40_mock_gmd) == 0,
              "W40 cross-check rejects 'A' when Fsys_GetMountDrives bit 'A' is 0");

        g_w40_fsys_scenario = 2; g_w40_fsys_probes = 0u; g_w40_fsys_nand_probes = 0u;
        g_w40_fsys_mount_mask = (1u << ('B' - 'A'));
        CHECK(xpan_fsys_probe_sd_drive(w40_mock_gdl, w40_mock_gmd) == 'B' && g_w40_fsys_nand_probes == 0u,
              "W40 Slot 2 /dev/mmcba lowercase 'b' resolves 'B'");

        g_w40_fsys_scenario = 3; g_w40_fsys_probes = 0u; g_w40_fsys_nand_probes = 0u;
        g_w40_fsys_mount_mask = 0xFFFFFFFFu;
        CHECK(xpan_fsys_probe_sd_drive(w40_mock_gdl, w40_mock_gmd) == 0 &&
              g_w40_fsys_probes == 31u && g_w40_fsys_nand_probes == 0u,
              "W40 NAND-only (/dev/nflasha15 mounted) probes all 17 SD devs and fails closed (drv==0, 0 NAND!)");
    }

    /* Issue #11 regressions: 1-based Ver. 2.01 PRM_temperature_state_box/battery + explicit uncertain-temp HUD warning */
    {
        CHECK(xpan_decode_sony_temp_warn_201(0u, 0u) == 0u, "Issue #11: UNKNOWN(0) -> no warn");
        CHECK(xpan_decode_sony_temp_warn_201(1u, 1u) == 0u, "Issue #11: NORMAL(1) in cool standby -> NO HOT!");
        CHECK(xpan_decode_sony_temp_warn_201(2u, 1u) == 1u, "Issue #11: PREHIGH(2) -> warn 1");
        CHECK(xpan_decode_sony_temp_warn_201(1u, 3u) == 2u, "Issue #11: NEARHIGH(3) -> warn 2");
        CHECK(xpan_decode_sony_temp_warn_201(4u, 1u) == 3u, "Issue #11: HIGH(4) -> warn 3");
        struct xpan_cinema_telem tt;
        memset(&tt, 0, sizeof(tt));
        tt.imager_temp_c = XPAN_TEMP_INVALID; tt.board_temp_c = XPAN_TEMP_INVALID; tt.temp_warn = 0u;
        char pbuf[72]; u32 acc = 0u;
        (void)xpan_build_status_pill_v3(3u, XPAN_HUD_ACTIVE_MODS, 0u, 1u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, NULL, NULL, &tt, pbuf, &acc);
        CHECK(strstr(pbuf, "HOT") == NULL && strstr(pbuf, "HEAT") == NULL, "Issue #11: cool standby pill has NO HOT!/HEAT?");
        tt.temp_warn = 1u;
        (void)xpan_build_status_pill_v3(3u, XPAN_HUD_ACTIVE_MODS, 0u, 1u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, NULL, NULL, &tt, pbuf, &acc);
        CHECK(strstr(pbuf, "HEAT?") != NULL, "Issue #11: PREHIGH with unavail temp shows HEAT?");
        tt.temp_warn = 2u;
        (void)xpan_build_status_pill_v3(3u, XPAN_HUD_ACTIVE_MODS, 0u, 1u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, NULL, NULL, &tt, pbuf, &acc);
        CHECK(strstr(pbuf, "HOT?!") != NULL, "Issue #11: NEARHIGH with unavail temp shows HOT?!");
        tt.imager_temp_c = 65;
        (void)xpan_build_status_pill_v3(3u, XPAN_HUD_ACTIVE_MODS, 0u, 1u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u, NULL, NULL, &tt, pbuf, &acc);
        CHECK(strstr(pbuf, "65C!") != NULL, "Issue #11: valid 65C reading shows 65C!");
    }

    /* Wave 54: GFX100RF Surround View 50% Translucent OVF Outer Matte for XPAN 65:24 / 2.40:1 / 1:1 */
    {
        u8 w54_gfxeng[0x400]; memset(w54_gfxeng, 0, sizeof(w54_gfxeng));
        g_sysmode = 2u; g_active_sid = 0u; g_host_data.swipe_clean_mute = 0u;
        g_host_data.hud_mode = XPAN_HUD_TOASTS_ONLY;
        g_fb_fmt = 1u; g_fb_w = 640u; g_fb_h = 480u; g_fb_rowpx = 640u;
        CHECK(xpan_get_surround_view() == 0u, "W54 Surround View defaults to OFF (Solid Blackout)");

        /* Toggle Surround View ON -> sets bit 30, emits UXMB toast, arms 2-FB repaint */
        CHECK(xpan_toggle_surround_view() == 1u && xpan_get_surround_view() == 1u,
              "W54 xpan_toggle_surround_view enables Surround View");
        CHECK(g_host_data.dirty_boost == 2u && g_host_data.clear_ticks == 2u,
              "W54 Surround View toggle arms dirty_boost & clear_ticks");

        /* (a) XPAN 65:24 letterbox in Surround View on 640x480 RGBA4444 */
        CHECK(xpan_commit(1532u) == 1u && g_host_data.crop_ratio == XPAN_CROP_65_24,
              "W54 select 65:24 XPAN");
        u32 bh65 = 0u, bw65 = 0u;
        xpan_calc_crop_bars(640u, 480u, 3u, 2u, XPAN_CROP_65_24, &bh65, &bw65);
        CHECK(bh65 > 0u && bw65 == 0u, "W54 65:24 XPAN uses top/bottom letterbox bars");
        memset(g_fb16[0], 0, 640u * 480u * sizeof(u16));
        g_host_data.toast_active = 0u; g_host_data.toast_pending = 0u;
        CHECK(xpan_hook_draw_fb(w54_gfxeng) == 1u, "W54 LiveView draws 65:24 Surround View");
        CHECK(g_fb16[0][16u * 640u + 50u] == 0xFFFFu, "W54 opaque Sony HUD preserved verbatim under Surround View!");
        CHECK(g_fb16[0][20u * 640u + 100u] == XPAN_RGBA4444_SURROUND, "W54 65:24 top outer scrim is 0x0007");
        CHECK(g_fb16[0][(480u - 20u) * 640u + 100u] == 0xFFFFu, "W54 bottom Sony HUD preserved verbatim under Surround View!");
        CHECK(g_fb16[0][(480u - 20u) * 640u + 120u] == XPAN_RGBA4444_SURROUND, "W54 65:24 bottom outer scrim is 0x0007");
        CHECK(g_fb16[0][(bh65 - 1u) * 640u + 100u] == XPAN_RGBA4444_OVF_GUIDE, "W54 65:24 top OVF bright hairline");
        CHECK(g_fb16[0][(480u - bh65) * 640u + 100u] == XPAN_RGBA4444_OVF_GUIDE, "W54 65:24 bottom OVF bright hairline");
        CHECK(g_fb16[0][240u * 640u + 320u] == 0x0000u, "W54 65:24 interior 100% transparent");
        /* Strict idempotency on second pass */
        xpan_paint_bars_on_offbitmap_ex(g_fb16[0], 640u, 480u, 640u, 1u, bh65, 1u);
        CHECK(g_fb16[0][20u * 640u + 100u] == XPAN_RGBA4444_SURROUND &&
              g_fb16[0][(bh65 - 1u) * 640u + 100u] == XPAN_RGBA4444_OVF_GUIDE,
              "W54 Surround View letterbox RGBA4444 is strictly idempotent");

        /* (b) 2.40:1 letterbox in Surround View on 1024x768 ABGR8888 EVF */
        u32 bh240 = 0u, bw240 = 0u;
        xpan_calc_crop_bars(1024u, 768u, 4u, 3u, XPAN_CROP_240_1, &bh240, &bw240);
        CHECK(bh240 > 0u && bw240 == 0u, "W54 2.40:1 EVF letterbox bar_h > 0");
        memset(g_fb32[0], 0, 1024u * 768u * sizeof(u32));
        g_fb32[0][10u * 1024u + 10u] = 0xFFCCDDEEu; /* Opaque EVF HUD */
        g_fb32[0][10u * 1024u + 12u] = 0x80FFFFFFu; /* Semi-transparent AA HUD edge */
        xpan_paint_bars_on_offbitmap_ex(g_fb32[0], 1024u, 768u, 1024u, 2u, bh240, 1u);
        CHECK(g_fb32[0][10u * 1024u + 10u] == 0xFFCCDDEEu, "W54 2.40:1 EVF opaque HUD preserved");
        CHECK(((g_fb32[0][10u * 1024u + 12u] >> 24u) & 0xFFu) > 0x80u, "W54 2.40:1 EVF AA HUD blended under scrim");
        CHECK(g_fb32[0][20u * 1024u + 200u] == XPAN_ABGR8888_SURROUND, "W54 2.40:1 EVF outer scrim is 0x78000000");
        CHECK(g_fb32[0][(bh240 - 1u) * 1024u + 200u] == XPAN_ABGR8888_OVF_GUIDE, "W54 2.40:1 EVF OVF hairline");
        CHECK(g_fb32[0][384u * 1024u + 512u] == 0x00000000u, "W54 2.40:1 EVF interior 100% transparent");
        xpan_paint_bars_on_offbitmap_ex(g_fb32[0], 1024u, 768u, 1024u, 2u, bh240, 1u);
        CHECK(g_fb32[0][20u * 1024u + 200u] == XPAN_ABGR8888_SURROUND &&
              g_fb32[0][(bh240 - 1u) * 1024u + 200u] == XPAN_ABGR8888_OVF_GUIDE,
              "W54 Surround View ABGR8888 strictly idempotent");

        /* (c) 1:1 pillarbox in Surround View on RGBA4444 */
        u32 bh11 = 0u, bw11 = 0u;
        xpan_calc_crop_bars(640u, 480u, 3u, 2u, XPAN_CROP_1_1, &bh11, &bw11);
        CHECK(bh11 == 0u && bw11 == 107u, "W54 1:1 LCD pillarbox bar_w == 107");
        memset(g_fb16[0], 0, 640u * 480u * sizeof(u16));
        g_fb16[0][240u * 640u + 10u] = 0xF00Fu;
        xpan_paint_pillarbox_on_offbitmap_ex(g_fb16[0], 640u, 480u, 640u, 1u, bw11, 1u);
        CHECK(g_fb16[0][240u * 640u + 10u] == 0xF00Fu, "W54 1:1 pillarbox preserves opaque HUD");
        CHECK(g_fb16[0][240u * 640u + 20u] == XPAN_RGBA4444_SURROUND &&
              g_fb16[0][240u * 640u + 620u] == XPAN_RGBA4444_SURROUND,
              "W54 1:1 pillarbox left/right outer scrim is 0x0007");
        CHECK(g_fb16[0][240u * 640u + (bw11 - 1u)] == XPAN_RGBA4444_OVF_GUIDE &&
              g_fb16[0][240u * 640u + (640u - bw11)] == XPAN_RGBA4444_OVF_GUIDE,
              "W54 1:1 pillarbox OVF vertical hairlines");
        CHECK(g_fb16[0][240u * 640u + 320u] == 0x0000u, "W54 1:1 interior 100% transparent");

        /* (d) Toggle Surround View back OFF -> restores Solid Blackout! */
        CHECK(xpan_toggle_surround_view() == 0u && xpan_get_surround_view() == 0u,
              "W54 xpan_toggle_surround_view restores Solid Blackout");
        memset(g_fb16[0], 0, 640u * 480u * sizeof(u16));
        g_host_data.toast_active = 0u; g_host_data.toast_pending = 0u;
        CHECK(xpan_hook_draw_fb(w54_gfxeng) == 1u, "W54 LiveView draws 65:24 Solid Blackout");
        CHECK(g_fb16[0][20u * 640u + 100u] == XPAN_RGBA4444_BLACK, "W54 Solid Blackout restored cleanly");

        /* (e) Live C2/Delete 600 ms hold FSM unit verification */
        u32 ch = 0u, cf = 0u; u64 cp_ms = 0ULL;
        CHECK(xpan_surround_c2_step(1u, 1u, 1000ULL, &ch, &cf, &cp_ms) == 0u, "W54 C2 press start");
        CHECK(xpan_surround_c2_step(1u, 1u, 1300ULL, &ch, &cf, &cp_ms) == 0u, "W54 C2 300ms does not fire");
        CHECK(xpan_surround_c2_step(1u, 0u, 1350ULL, &ch, &cf, &cp_ms) == 0u, "W54 C2 quick release resets");
        CHECK(xpan_surround_c2_step(1u, 1u, 2000ULL, &ch, &cf, &cp_ms) == 0u, "W54 C2 hold start");
        CHECK(xpan_surround_c2_step(1u, 1u, 2600ULL, &ch, &cf, &cp_ms) == 1u, "W54 C2 600ms hold fires ONCE");
        CHECK(xpan_surround_c2_step(1u, 1u, 2900ULL, &ch, &cf, &cp_ms) == 0u, "W54 C2 held further does not re-fire");
        CHECK(xpan_surround_c2_step(0u, 1u, 3600ULL, &ch, &cf, &cp_ms) == 0u, "W54 C2 suppressed when ineligible");
    }

    printf("ALL %u HOST ASSERTIONS PASSED (test_xpan_stills_v1)\n", g_asserts_passed);
    free(stock_cp);
    free(g_appfw_img);
    free(g_cp_img);
    free(g_cp_baseline);
    return 0;
}
