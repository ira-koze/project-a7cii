/*
 * frame_guides_block.c — Wave 15.2 Master 23-Grid Composition Atlas, Dual-Aspect Cinema Frame Guides
 *                        & HUD-Preserving NEON Matte Shading
 *                        Freestanding PIC AArch64 runtime block (Level 37 anonymous RX + 4 KB RW page)
 * Target: Sony ILCE-7CM2 (a7C II, Ver. 2.01)
 *
 * Triple Self-Contained Dead Donor Leaves (ZERO appFw RX cave, ZERO NVRAM, ZERO paid license bypass!):
 *   Leaf 1: "Frame Guides"     @ 0x05a59068 (didx=0x42c, grp=1055, 12 native iconless rows 3209..3220)
 *           Custom Key: Tab 0 G12 Marker Display slot[2] (0x3e50884), event (0x02160026, 0x02160027)
 *   Leaf 2: "Guide Matte"      @ 0x05a53430 (didx=0x42e, grp=1057,  6 native iconless rows 3234..3239)
 *           Custom Key: Tab 0 G12 Marker Display slot[3] (0x3e50994), event (0x02160092, 0x02160093)
 *   Leaf 3: "Composition Grid" @ 0x05a86b50 (didx=0x166, grp=357,  23 native exclusive rows 1188..1210)
 *           Custom Key: Tab 0 G12 Marker Display slot[4] (0x3e50aa4), event (0x02160094, 0x02160095)
 *
 * Lock-Free Render Discovery:
 *   xpan_stills_c2_v1::xpan_hook_draw_fb discovers &H via *(appFw + 0x05a59068 + 0xa8) & ~0xfffULL,
 *   verifies magic=='FMGD', version in {1,2}, base==appFw, blk+e_avail==fn_va, and invokes
 *   fg_render_offbitmap(...) directly on Sony's OffBitmap UNDER Sony HUD and BEFORE Cinema Toasts & Scopes!
 */
#include "frame_guides_core.h"

#ifdef __ARM_NEON
#include <arm_neon.h>
#endif

typedef void *(*dlsym_t)(void *handle, const char *name);
typedef fg_u32 *(*mode_t_)(void);
typedef int (*mktext_t)(void *table, const char *text, void *record_ptr);

struct fg_label_slot { fg_u32 va_a, va_b, exp_a, exp_b; char text[20]; };

#include "frame_guides_pool.h"

_Static_assert(sizeof(struct fg_hdr) == 0x40u, "fg_hdr must be 64 bytes");

/*
 * First 6 u32 words match standard Level 36/37/38 summary ABI:
 *   dw[0..5]  : staged, gets, commits, last (guide_mode 0..11), label, label_id
 * Extended Level 36 telemetry & lock-free peer state read by xpan_stills_c2_v1:
 *   dw[6]     : matte_mode (0..5; initialized lazily to FG_DEFAULT_MATTE=2)
 *   dw[7]     : change_seq (incremented on every guide/matte/grid change)
 *   dw[8]     : last_change_kind (1=guide changed, 2=matte changed, 3=composition grid changed)
 *   dw[9]     : matte_staged
 *   dw[10]    : matte_commits
 *   dw[11]    : render_calls
 *   dw[12]    : last_vp_xy ((vx << 16) | vy)
 *   dw[13]    : last_vp_wh ((vw << 16) | vh)
 *   dw[14]    : last_pg_xy ((gx << 16) | gy)
 *   dw[15]    : last_pg_wh ((gw << 16) | gh)
 *   dw[16]    : matte_inited (0 -> default FG_DEFAULT_MATTE=2)
 *   dw[17]    : wakeup_calls
 *   dw[18]    : grid_mode (0..22, Wave 15.2 Leaf 3 Master 23-Grid Composition Atlas)
 *   dw[19]    : grid_staged
 *   dw[20]    : grid_commits
 *   dw[21]    : grid_gets
 */
struct fg_data {
    fg_u32 staged, gets, commits, last, label, label_id;
    fg_u32 matte_mode, change_seq, last_change_kind, matte_staged;
    fg_u32 matte_commits, render_calls;
    fg_u32 last_vp_xy, last_vp_wh, last_pg_xy, last_pg_wh;
    fg_u32 matte_inited, wakeup_calls;
    fg_u32 grid_mode, grid_staged, grid_commits, grid_gets;
    fg_u64 rec[2u * FG_NLABELS];
};

_Static_assert(__builtin_offsetof(struct fg_data, last)             == 0x0cu, "dw[3] guide_mode");
_Static_assert(__builtin_offsetof(struct fg_data, matte_mode)       == 0x18u, "dw[6] matte_mode");
_Static_assert(__builtin_offsetof(struct fg_data, change_seq)       == 0x1cu, "dw[7] change_seq");
_Static_assert(__builtin_offsetof(struct fg_data, last_change_kind) == 0x20u, "dw[8] last_change_kind");
_Static_assert(__builtin_offsetof(struct fg_data, grid_mode)        == 0x48u, "dw[18] grid_mode");
_Static_assert(__builtin_offsetof(struct fg_data, grid_commits)     == 0x50u, "dw[20] grid_commits");
_Static_assert(sizeof(struct fg_data) <= 4096u, "fg_data must fit in 4KB data page");

/* Leica / ARRI Composition Grid Palette (semi-transparent warm ivory-gold + crisp dark contrast shadow) */
#define FG_GRID_SHD16  0x0007u      /* 47% black drop-shadow (RGBA4444) */
#define FG_GRID_SHD32  0x78000000u  /* 47% black drop-shadow (ABGR8888) */
#define FG_GRID_SEC16  0xDC89u      /* 60% muted warm gold (sub-guides / reciprocals) */
#define FG_GRID_SEC32  0x9888C8DCu  /* 60% muted warm gold (ABGR8888) */
#define FG_GRID_PRI16  0xFEBCu      /* 80% crisp warm ivory-gold (main lines & spiral) */
#define FG_GRID_PRI32  0xCCBCEEF8u  /* 80% crisp warm ivory-gold (ABGR8888) */
#define FG_GRID_ACC16  0xFD6Eu      /* 93% warm Leica gold (focal power-point ticks) */
#define FG_GRID_ACC32  0xEE64D4FFu  /* 93% warm Leica gold (ABGR8888) */

/* Wave 31 Subtlety #4: Simultaneous Dual-Delivery Creator Safe Hairlines (27-33% alpha!) */
#define FG_DUAL_HAIR16 0x9FF5u      /* 33.3% alpha (5/15) icy cyan-white vertical 9:16 & 3:2 OG rails */
#define FG_DUAL_HAIR32 0x55FFF098u  /* 33.3% alpha (85/255) ABGR8888 */
#define FG_DUAL_SAFE16 0xFFF4u      /* 26.7% alpha (4/15) soft white 90% Reels/TikTok vertical safe rails */
#define FG_DUAL_SAFE32 0x45FFFFFFu  /* 27.1% alpha (69/255) ABGR8888 */

#ifndef HOST_TEST
__attribute__((section(".text.0hdr"), used))
static const volatile struct fg_hdr H = {
    FG_MAGIC, FG_VERSION, 0UL, 0UL,
    0x40u, 0u, 0u, 0u, 0u, FG_NMODES, 0u, 0u, 0u, 0u
};
#define DATA() ((volatile struct fg_data *)H.data)
#define APPFW_FN(type, addr) ((type)(H.base + (addr)))

static inline long sc1(long n, long a) {
    register long x8 __asm__("x8") = n, x0 __asm__("x0") = a;
    __asm__ volatile("svc #0" : "+r"(x0) : "r"(x8) : "memory", "cc");
    return x0;
}
static inline long sc3(long n, long a, long b, long c) {
    register long x8 __asm__("x8") = n, x0 __asm__("x0") = a, x1 __asm__("x1") = b, x2 __asm__("x2") = c;
    __asm__ volatile("svc #0" : "+r"(x0) : "r"(x8), "r"(x1), "r"(x2) : "memory", "cc");
    return x0;
}
static inline long sc4(long n, long a, long b, long c, long d) {
    register long x8 __asm__("x8") = n, x0 __asm__("x0") = a, x1 __asm__("x1") = b, x2 __asm__("x2") = c, x3 __asm__("x3") = d;
    __asm__ volatile("svc #0" : "+r"(x0) : "r"(x8), "r"(x1), "r"(x2), "r"(x3) : "memory", "cc");
    return x0;
}
#else
extern struct fg_data g_fg_host_data;
#define DATA() (&g_fg_host_data)
extern fg_u32 host_fg_sysmode(void);
extern fg_u32 host_fg_label_make(void);
extern void   host_fg_request_redraw(void);
#endif

/* =========================================================================
 * Pure Geometry Math: Active Viewport + Dual-Aspect Inscription (0 float!)
 * ========================================================================= */

static void fg_dsq_mul(fg_u32 dsq_idx, fg_u32 *mul_n, fg_u32 *mul_d) {
    switch (dsq_idx) {
    case 1u:  *mul_n = 4u; *mul_d = 3u; break; /* 1.33x H */
    case 2u:  *mul_n = 3u; *mul_d = 2u; break; /* 1.50x H */
    case 3u:  *mul_n = 8u; *mul_d = 5u; break; /* 1.60x H */
    case 4u:  *mul_n = 9u; *mul_d = 5u; break; /* 1.80x H */
    case 5u:  *mul_n = 2u; *mul_d = 1u; break; /* 2.00x H */
    case 6u:  *mul_n = 3u; *mul_d = 4u; break; /* 1.33x V (90-deg lens: divides width!) */
    case 7u:  *mul_n = 2u; *mul_d = 3u; break; /* 1.50x V (90-deg lens: divides width!) */
    case 8u:  *mul_n = 5u; *mul_d = 8u; break; /* 1.60x V (90-deg lens: divides width!) */
    case 9u:  *mul_n = 5u; *mul_d = 9u; break; /* 1.80x V (90-deg lens: divides width!) */
    case 10u: *mul_n = 1u; *mul_d = 2u; break; /* 2.00x V (90-deg lens: divides width!) */
    default:  *mul_n = 1u; *mul_d = 1u; break; /* Off */
    }
}

/* Compute exact active video viewport (vx, vy, vw, vh) & its effective physical aspect (src_n / src_d). */
void fg_compute_active_viewport(
    fg_u32 bmp_w, fg_u32 bmp_h, fg_u32 sm, fg_u32 disp_num, fg_u32 disp_den,
    fg_u32 og_mode, fg_u32 dsq_idx, fg_u32 xpan_mode,
    fg_rect_t *out_vp, fg_u32 *out_src_n, fg_u32 *out_src_d)
{
    if (!out_vp || bmp_w == 0u || bmp_h == 0u || disp_num == 0u || disp_den == 0u) return;

    /* 1. Base capture aspect (width / height) */
    fg_u32 base_n = 3u, base_d = 2u;
    if (sm == 2u) {
        if (xpan_mode == 1u)      { base_n = 65u; base_d = 24u; }
        else if (xpan_mode == 2u) { base_n = 47u; base_d = 20u; }
        else                      { base_n = 3u;  base_d = 2u;  }
    } else {
        if (og_mode == FG_OG_MODE_4K_3_2 || og_mode == FG_OG_MODE_57K_3_2) {
            base_n = 3u;  base_d = 2u; /* 3:2 Open Gate */
        } else if ((og_mode >= FG_OG_MODE_69K_240 && og_mode <= FG_OG_MODE_4K_240) ||
                   og_mode == FG_OG_MODE_SCOPE120P) {
            base_n = 12u; base_d = 5u; /* 2.40:1 CinemaScope (4K/5.7K/6.9K + Wave 22 scope120p) */
        } else if (og_mode == FG_OG_MODE_4_3_PAL) {
            base_n = 4u;  base_d = 3u; /* 4:3 PAL Open Gate (5.7K 4:3) */
        } else {
            base_n = 16u; base_d = 9u; /* Stock 16:9 Movie */
        }
    }

    fg_u32 mul_n = 1u, mul_d = 1u;
    if (!(sm == 2u && xpan_mode != 0u)) {
        fg_dsq_mul(dsq_idx, &mul_n, &mul_d);
    }

    fg_u32 src_n = base_n * mul_n;
    fg_u32 src_d = base_d * mul_d;
    if (out_src_n) *out_src_n = src_n;
    if (out_src_d) *out_src_d = src_d;

    /* 2. Fit (src_n / src_d) inside physical panel (disp_num / disp_den) mapped onto (bmp_w, bmp_h) */
    fg_u64 lhs = (fg_u64)src_n * (fg_u64)disp_den;
    fg_u64 rhs = (fg_u64)disp_num * (fg_u64)src_d;

    /* Snap exact or <= 1% match to full-bleed */
    if (lhs == rhs ||
        (lhs > rhs && (lhs - rhs) * 100ULL <= lhs) ||
        (rhs > lhs && (rhs - lhs) * 100ULL <= rhs)) {
        out_vp->x = 0u; out_vp->y = 0u; out_vp->w = bmp_w; out_vp->h = bmp_h;
        return;
    }

    if (lhs > rhs) {
        /* Wider than panel -> letterbox */
        fg_u32 vh = (fg_u32)(((fg_u64)bmp_h * rhs + (lhs >> 1u)) / lhs);
        vh &= ~1u;
        if (vh < 4u) vh = 4u;
        if (vh > bmp_h) vh = bmp_h;
        fg_u32 vy = (bmp_h - vh) >> 1u;
        out_vp->x = 0u;
        out_vp->y = vy;
        out_vp->w = bmp_w;
        out_vp->h = bmp_h - 2u * vy;
    } else {
        /* Taller than panel -> pillarbox (e.g. 3:2 Open Gate on 16:9 HDMI) */
        fg_u32 vw = (fg_u32)(((fg_u64)bmp_w * lhs + (rhs >> 1u)) / rhs);
        vw &= ~1u;
        if (vw < 4u) vw = 4u;
        if (vw > bmp_w) vw = bmp_w;
        fg_u32 vx = (bmp_w - vw) >> 1u;
        out_vp->x = vx;
        out_vp->y = 0u;
        out_vp->w = bmp_w - 2u * vx;
        out_vp->h = bmp_h;
    }
}

/* Inscribe desired physical aspect (g_n / g_d) centered inside container rect `c` whose physical aspect is (c_n / c_d). */
void fg_inscribe_aspect(
    const fg_rect_t *c, fg_u32 c_n, fg_u32 c_d,
    fg_u32 g_n, fg_u32 g_d, fg_rect_t *out)
{
    if (!c || !out || c->w == 0u || c->h == 0u || c_n == 0u || c_d == 0u || g_n == 0u || g_d == 0u) {
        return;
    }
    fg_u64 lhs = (fg_u64)g_n * (fg_u64)c_d;
    fg_u64 rhs = (fg_u64)c_n * (fg_u64)g_d;

    if (lhs == rhs ||
        (lhs > rhs && (lhs - rhs) * 100ULL <= lhs) ||
        (rhs > lhs && (rhs - lhs) * 100ULL <= rhs)) {
        *out = *c;
        return;
    }

    if (lhs > rhs) {
        /* Guide is wider than container -> full width, letterboxed height */
        fg_u32 gh = (fg_u32)(((fg_u64)c->h * rhs + (lhs >> 1u)) / lhs);
        gh &= ~1u;
        if (gh < 4u) gh = 4u;
        if (gh > c->h) gh = c->h;
        fg_u32 dy = (c->h - gh) >> 1u;
        out->x = c->x;
        out->y = c->y + dy;
        out->w = c->w;
        out->h = c->h - 2u * dy;
    } else {
        /* Guide is taller/narrower than container -> full height, pillarboxed width */
        fg_u32 gw = (fg_u32)(((fg_u64)c->w * lhs + (rhs >> 1u)) / rhs);
        gw &= ~1u;
        if (gw < 4u) gw = 4u;
        if (gw > c->w) gw = c->w;
        fg_u32 dx = (c->w - gw) >> 1u;
        out->x = c->x + dx;
        out->y = c->y;
        out->w = c->w - 2u * dx;
        out->h = c->h;
    }
}

/* Inset a rect symmetrically to `pct` percent (e.g. 90% Action Safe or 80% Title Safe). */
static void fg_inset_percent(const fg_rect_t *r, fg_u32 pct, fg_rect_t *out) {
    fg_u32 dx = (r->w * (100u - pct) + 100u) / 200u;
    fg_u32 dy = (r->h * (100u - pct) + 100u) / 200u;
    out->x = r->x + dx;
    out->y = r->y + dy;
    out->w = (r->w > 2u * dx) ? (r->w - 2u * dx) : 2u;
    out->h = (r->h > 2u * dy) ? (r->h - 2u * dy) : 2u;
}

void fg_compute_layout_ex(
    fg_u32 bmp_w, fg_u32 bmp_h, fg_u32 sm, fg_u32 disp_num, fg_u32 disp_den,
    fg_u32 og_mode, fg_u32 dsq_idx, fg_u32 xpan_mode,
    fg_u32 guide_mode, fg_u32 matte_mode, fg_u32 grid_mode, fg_u32 fc_active,
    fg_layout_t *out)
{
    if (!out) return;
    out->vp.x = 0u; out->vp.y = 0u; out->vp.w = 0u; out->vp.h = 0u;
    out->primary = out->vp;
    out->secondary = out->vp;
    out->grid_rect = out->vp;
    out->has_primary = 0u;
    out->has_secondary = 0u;
    out->has_thirds = 0u;
    out->has_grid = 0u;
    out->grid_mode = FG_GRID_OFF;
    out->has_center_cross = 0u;
    out->has_center_dot = 0u;
    out->secondary_is_title_safe = 0u;
    out->matte_allowed = 0u;

    int guide_on = (guide_mode != FG_MODE_OFF && guide_mode < FG_NMODES);
    int grid_on  = (grid_mode  != FG_GRID_OFF && grid_mode  < FG_NGRIDS);
    if (!guide_on && !grid_on) return;

    fg_u32 src_n = 3u, src_d = 2u;
    fg_compute_active_viewport(bmp_w, bmp_h, sm, disp_num, disp_den,
                               og_mode, dsq_idx, xpan_mode,
                               &out->vp, &src_n, &src_d);
    if (out->vp.w < 16u || out->vp.h < 16u) return;

    if (guide_on) {
        fg_u32 p_n = 0u, p_d = 0u;
        fg_u32 s_n = 0u, s_d = 0u;
        fg_u32 want_matte = 1u;

        switch (guide_mode) {
        case FG_MODE_240_SCOPE:
            p_n = 12u;  p_d = 5u;   out->has_center_cross = 1u;
            break;
        case FG_MODE_185_CINEMA:
            p_n = 185u; p_d = 100u; out->has_center_cross = 1u;
            break;
        case FG_MODE_16_9:
            p_n = 16u;  p_d = 9u;   out->has_center_cross = 1u;
            break;
        case FG_MODE_16_9_AND_9_16:
            p_n = 16u;  p_d = 9u;   s_n = 9u; s_d = 16u; out->has_center_dot = 1u;
            break;
        case FG_MODE_240_AND_9_16:
            p_n = 12u;  p_d = 5u;   s_n = 9u; s_d = 16u; out->has_center_dot = 1u;
            break;
        case FG_MODE_240_AND_4_5:
            p_n = 12u;  p_d = 5u;   s_n = 4u; s_d = 5u;  out->has_center_dot = 1u;
            break;
        case FG_MODE_65_24_XPAN:
            p_n = 65u;  p_d = 24u;  out->has_center_cross = 1u;
            break;
        case FG_MODE_9_16_VERT:
            p_n = 9u;   p_d = 16u;  out->has_center_cross = 1u;
            break;
        case FG_MODE_4_5_PORTRAIT:
            p_n = 4u;   p_d = 5u;   out->has_center_cross = 1u;
            break;
        case FG_MODE_1_1_SQUARE:
            p_n = 1u;   p_d = 1u;   out->has_center_cross = 1u;
            break;
        case FG_MODE_ACTION_TITLE:
            fg_inset_percent(&out->vp, 90u, &out->primary);
            fg_inset_percent(&out->vp, 80u, &out->secondary);
            out->has_primary = 1u;
            out->has_secondary = 1u;
            out->secondary_is_title_safe = 1u;
            out->has_thirds = 1u;
            out->has_center_cross = 1u;
            want_matte = 0u;
            break;
        default:
            break;
        }

        if (p_n != 0u) {
            fg_inscribe_aspect(&out->vp, src_n, src_d, p_n, p_d, &out->primary);
            out->has_primary = 1u;
            if (guide_mode == FG_MODE_9_16_VERT || guide_mode == FG_MODE_4_5_PORTRAIT) {
                fg_inset_percent(&out->primary, 90u, &out->secondary);
                out->has_secondary = 1u;
                out->secondary_is_title_safe = 1u;
            }
        }
        if (s_n != 0u) {
            /* Secondary social/portrait guide spans full active viewport height (Open Gate dual-delivery!) */
            fg_inscribe_aspect(&out->vp, src_n, src_d, s_n, s_d, &out->secondary);
            out->has_secondary = 1u;
        }
        if (matte_mode == FG_MATTE_50_THIRDS && out->has_primary) {
            out->has_thirds = 1u;
        }

        /* Industry-standard ARRI/SmallHD rule: auto-suppress matte darkening when False Color is active
         * so exposure IRE readings outside the guide are never darkened, while keeping opaque hairlines! */
        if (want_matte && matte_mode != FG_MATTE_0 && fc_active == 0u) {
            out->matte_allowed = 1u;
        }
    }

    /* Composition Grid conforms strictly to active Primary Frame Guide rect when Frame Guide is On,
     * or automatically fills the active video viewport (3:2 Open Gate / 16:9 / 2.4:1) when Off! */
    if (grid_on) {
        out->grid_rect = out->has_primary ? out->primary : out->vp;
        if (out->grid_rect.w >= 16u && out->grid_rect.h >= 16u) {
            out->has_grid  = 1u;
            out->grid_mode = grid_mode;
            /* Avoid clashing legacy Rule-of-Thirds overlay underneath explicit Golden/Symmetry grid */
            out->has_thirds = 0u;
        }
    }
}

void fg_compute_layout(
    fg_u32 bmp_w, fg_u32 bmp_h, fg_u32 sm, fg_u32 disp_num, fg_u32 disp_den,
    fg_u32 og_mode, fg_u32 dsq_idx, fg_u32 xpan_mode,
    fg_u32 guide_mode, fg_u32 matte_mode, fg_u32 fc_active,
    fg_layout_t *out)
{
    fg_compute_layout_ex(bmp_w, bmp_h, sm, disp_num, disp_den,
                         og_mode, dsq_idx, xpan_mode,
                         guide_mode, matte_mode, FG_GRID_OFF, fc_active, out);
}

/* =========================================================================
 * Exact Pure-Integer Geometry Solvers for All 5 Golden & Symmetry Grids
 * (0 floating point, 0 overflow, landscape & portrait exact!)
 * ========================================================================= */

static inline fg_u32 fg_mul_ratio_round(fg_u32 span, fg_u64 num, fg_u64 den) {
    return (fg_u32)(((fg_u64)span * num + (den >> 1u)) / den);
}

/* 1. Phi Grid (1 : 0.618 : 1): exact golden-ratio lines at 0.381966 & 0.618034 */
void fg_compute_phi_grid(const fg_rect_t *r, fg_phi_geom_t *out) {
    if (!r || !out || r->w < 4u || r->h < 4u) return;
    fg_u32 W = r->w - 1u;
    fg_u32 H = r->h - 1u;
    out->vx1 = r->x + fg_mul_ratio_round(W, FG_PHI_COMP, FG_PHI_SCALE);
    out->vx2 = r->x + fg_mul_ratio_round(W, FG_PHI_INV,  FG_PHI_SCALE);
    out->hy1 = r->y + fg_mul_ratio_round(H, FG_PHI_COMP, FG_PHI_SCALE);
    out->hy2 = r->y + fg_mul_ratio_round(H, FG_PHI_INV,  FG_PHI_SCALE);
}

/* 2. Diagonal Phi Grid: 8 corner-to-golden-edge rays whose exact pairwise intersections
 *    form all 4 Phi power points:
 *      TL(0,0)->R2(1,1/phi)   x  BR(1,1)->T1(1-1/phi,0)  == TR-Phi (1/phi, 1-1/phi)
 *      TL(0,0)->B2(1/phi,1)   x  BR(1,1)->L1(0,1-1/phi)  == BL-Phi (1-1/phi, 1/phi)
 *      TR(1,0)->L2(0,1/phi)   x  BL(0,1)->T2(1/phi,0)    == TL-Phi (1-1/phi, 1-1/phi)
 *      TR(1,0)->B1(1-1/phi,1) x  BL(0,1)->R1(1,1-1/phi)  == BR-Phi (1/phi, 1/phi) */
void fg_compute_diag_phi(const fg_rect_t *r, fg_diag_phi_geom_t *out) {
    if (!r || !out || r->w < 4u || r->h < 4u) return;
    fg_phi_geom_t phi;
    fg_compute_phi_grid(r, &phi);
    fg_i32 x0 = (fg_i32)r->x, y0 = (fg_i32)r->y;
    fg_i32 x1 = (fg_i32)(r->x + r->w - 1u);
    fg_i32 y1 = (fg_i32)(r->y + r->h - 1u);
    fg_i32 vx1 = (fg_i32)phi.vx1, vx2 = (fg_i32)phi.vx2;
    fg_i32 hy1 = (fg_i32)phi.hy1, hy2 = (fg_i32)phi.hy2;

    out->px[0] = phi.vx1; out->px[1] = phi.vx2;
    out->py[0] = phi.hy1; out->py[1] = phi.hy2;

    /* Corner TL -> B2 & R2 */
    out->diag[0] = (fg_seg_t){ x0, y0, vx2, y1 };
    out->diag[1] = (fg_seg_t){ x0, y0, x1,  hy2 };
    /* Corner TR -> B1 & L2 */
    out->diag[2] = (fg_seg_t){ x1, y0, vx1, y1 };
    out->diag[3] = (fg_seg_t){ x1, y0, x0,  hy2 };
    /* Corner BL -> T2 & R1 */
    out->diag[4] = (fg_seg_t){ x0, y1, vx2, y0 };
    out->diag[5] = (fg_seg_t){ x0, y1, x1,  hy1 };
    /* Corner BR -> T1 & L1 */
    out->diag[6] = (fg_seg_t){ x1, y1, vx1, y0 };
    out->diag[7] = (fg_seg_t){ x1, y1, x0,  hy1 };
}

/* 3. Dynamic Symmetry (Jay Hambidge Armature):
 *    Baroque (BL->TR) + Sinister (TL->BR) + all 4 exact 90-degree reciprocals!
 *    Landscape (W>=H): x_recip = H^2 / W; Portrait (H>W): y_recip = W^2 / H (100% bounded!). */
void fg_compute_dynamic_symmetry(const fg_rect_t *r, fg_dyn_sym_geom_t *out) {
    if (!r || !out || r->w < 4u || r->h < 4u) return;
    fg_u32 W = r->w - 1u;
    fg_u32 H = r->h - 1u;
    fg_i32 x0 = (fg_i32)r->x, y0 = (fg_i32)r->y;
    fg_i32 x1 = (fg_i32)(r->x + W);
    fg_i32 y1 = (fg_i32)(r->y + H);

    out->baroque  = (fg_seg_t){ x0, y1, x1, y0 }; /* (W, -H) */
    out->sinister = (fg_seg_t){ x0, y0, x1, y1 }; /* (W, +H) */

    if (W >= H) {
        fg_u32 xr = (fg_u32)(((fg_u64)H * (fg_u64)H + (W >> 1u)) / (fg_u64)W);
        if (xr > W) xr = W;
        out->is_portrait = 0u;
        out->recip_len   = xr;
        /* Perp to Baroque (W, -H): TL -> (x0+xr, y1) and BR -> (x1-xr, y0) */
        out->recip[0] = (fg_seg_t){ x0, y0, x0 + (fg_i32)xr, y1 };
        out->recip[1] = (fg_seg_t){ x1, y1, x1 - (fg_i32)xr, y0 };
        /* Perp to Sinister (W, +H): TR -> (x1-xr, y1) and BL -> (x0+xr, y0) */
        out->recip[2] = (fg_seg_t){ x1, y0, x1 - (fg_i32)xr, y1 };
        out->recip[3] = (fg_seg_t){ x0, y1, x0 + (fg_i32)xr, y0 };
    } else {
        fg_u32 yr = (fg_u32)(((fg_u64)W * (fg_u64)W + (H >> 1u)) / (fg_u64)H);
        if (yr > H) yr = H;
        out->is_portrait = 1u;
        out->recip_len   = yr;
        /* Perp to Baroque (W, -H): TL -> (x1, y0+yr) and BR -> (x0, y1-yr) */
        out->recip[0] = (fg_seg_t){ x0, y0, x1, y0 + (fg_i32)yr };
        out->recip[1] = (fg_seg_t){ x1, y1, x0, y1 - (fg_i32)yr };
        /* Perp to Sinister (W, +H): TR -> (x0, y0+yr) and BL -> (x1, y1-yr) */
        out->recip[2] = (fg_seg_t){ x1, y0, x0, y0 + (fg_i32)yr };
        out->recip[3] = (fg_seg_t){ x0, y1, x1, y1 - (fg_i32)yr };
    }
}

/* 4. Golden Triangle (R: TL->BR + TR/BL 90 deg; L: TR->BL + TL/BR 90 deg):
 *    Exact orthogonal projection foot t = W^2 / (W^2 + H^2), works identically for landscape & portrait! */
void fg_compute_golden_triangle(const fg_rect_t *r, fg_u32 mirrored_l, fg_gold_tri_geom_t *out) {
    if (!r || !out || r->w < 4u || r->h < 4u) return;
    fg_u64 W = (fg_u64)(r->w - 1u);
    fg_u64 H = (fg_u64)(r->h - 1u);
    fg_u64 den = W * W + H * H;
    fg_u32 dx = (fg_u32)((W * W * W + (den >> 1u)) / den);
    fg_u32 dy = (fg_u32)((H * W * W + (den >> 1u)) / den);
    if (dx > (fg_u32)W) dx = (fg_u32)W;
    if (dy > (fg_u32)H) dy = (fg_u32)H;

    fg_i32 x0 = (fg_i32)r->x, y0 = (fg_i32)r->y;
    fg_i32 x1 = (fg_i32)(r->x + (fg_u32)W);
    fg_i32 y1 = (fg_i32)(r->y + (fg_u32)H);

    if (!mirrored_l) {
        /* Golden Triangle (R): TL -> BR diagonal, perp from TR to P1 and BL to P2 */
        fg_i32 p1x = x0 + (fg_i32)dx, p1y = y0 + (fg_i32)dy;
        fg_i32 p2x = x1 - (fg_i32)dx, p2y = y1 - (fg_i32)dy;
        out->main_diag = (fg_seg_t){ x0, y0, x1, y1 };
        out->perp[0]   = (fg_seg_t){ x1, y0, p1x, p1y };
        out->perp[1]   = (fg_seg_t){ x0, y1, p2x, p2y };
        out->foot_x[0] = p1x; out->foot_y[0] = p1y;
        out->foot_x[1] = p2x; out->foot_y[1] = p2y;
    } else {
        /* Golden Triangle (L): TR -> BL diagonal, perp from TL to Q1 and BR to Q2 */
        fg_i32 q1x = x1 - (fg_i32)dx, q1y = y0 + (fg_i32)dy;
        fg_i32 q2x = x0 + (fg_i32)dx, q2y = y1 - (fg_i32)dy;
        out->main_diag = (fg_seg_t){ x1, y0, x0, y1 };
        out->perp[0]   = (fg_seg_t){ x0, y0, q1x, q1y };
        out->perp[1]   = (fg_seg_t){ x1, y1, q2x, q2y };
        out->foot_x[0] = q1x; out->foot_y[0] = q1y;
        out->foot_x[1] = q2x; out->foot_y[1] = q2y;
    }
}

/* 5. Fibonacci Spiral (4 Quadrants: BR=0, BL=1, TR=2, TL=3):
 *    Proportional 1/phi golden-rectangle subdivision with exact C1-continuous quarter-ellipse arcs!
 *    On portrait frames (H > W), starts on phase 1 + mirrors X so every arc stays nearly circular
 *    while preserving the exact requested quadrant eye (0.7236, 0.7236) / mirrored! */
void fg_compute_fibonacci_spiral(const fg_rect_t *r, fg_u32 quadrant, fg_spiral_geom_t *out) {
    if (!r || !out || r->w < 8u || r->h < 8u) return;
    out->narcs = 0u;

    fg_u32 W = r->w - 1u;
    fg_u32 H = r->h - 1u;
    fg_i32 rx0 = (fg_i32)r->x, ry0 = (fg_i32)r->y;
    fg_i32 rx1 = rx0 + (fg_i32)W, ry1 = ry0 + (fg_i32)H;

    int flip_x = (quadrant == 1u || quadrant == 3u) ? 1 : 0; /* BL or TL */
    int flip_y = (quadrant == 2u || quadrant == 3u) ? 1 : 0; /* TR or TL */
    fg_u32 phase0 = 0u;
    if (H > W) {
        phase0 = 1u;
        flip_x ^= 1; /* Keep canonical eye in BR before user quadrant mirroring */
    }

    /* Subdivide canonical box [0..W] x [0..H] */
    fg_i32 bx0 = 0, by0 = 0, bx1 = (fg_i32)W, by1 = (fg_i32)H;

    for (fg_u32 k = 0u; k < FG_SPIRAL_MAX_ARCS; k++) {
        fg_u32 bw = (bx1 > bx0) ? (fg_u32)(bx1 - bx0) : 0u;
        fg_u32 bh = (by1 > by0) ? (fg_u32)(by1 - by0) : 0u;
        if (bw < 3u || bh < 3u) break;

        fg_u32 step = (phase0 + k) & 3u;
        fg_i32 cx = 0, cy = 0, sx_dir = 1, sy_dir = 1;
        fg_u32 ax = 0u, ay = 0u;
        fg_i32 stx = 0, sty = 0, enx = 0, eny = 0;
        fg_seg_t cut = { 0, 0, 0, 0 };

        if (step == 0u) {
            /* Cut left 1/phi: TL quadrant arc from (bx0, by1) -> (sx, by0), center (sx, by1) */
            fg_u32 dw = fg_mul_ratio_round(bw, FG_PHI_INV, FG_PHI_SCALE);
            if (dw < 1u) dw = 1u;
            if (dw >= bw) dw = bw - 1u;
            fg_i32 sx = bx0 + (fg_i32)dw;
            cx = sx; cy = by1; ax = dw; ay = bh; sx_dir = -1; sy_dir = -1;
            stx = bx0; sty = by1; enx = sx; eny = by0;
            cut = (fg_seg_t){ sx, by0, sx, by1 };
            bx0 = sx;
        } else if (step == 1u) {
            /* Cut top 1/phi: TR quadrant arc from (bx0, by0) -> (bx1, sy), center (bx0, sy) */
            fg_u32 dh = fg_mul_ratio_round(bh, FG_PHI_INV, FG_PHI_SCALE);
            if (dh < 1u) dh = 1u;
            if (dh >= bh) dh = bh - 1u;
            fg_i32 sy = by0 + (fg_i32)dh;
            cx = bx0; cy = sy; ax = bw; ay = dh; sx_dir = 1; sy_dir = -1;
            stx = bx0; sty = by0; enx = bx1; eny = sy;
            cut = (fg_seg_t){ bx0, sy, bx1, sy };
            by0 = sy;
        } else if (step == 2u) {
            /* Cut right 1/phi: BR quadrant arc from (bx1, by0) -> (sx, by1), center (sx, by0) */
            fg_u32 dw = fg_mul_ratio_round(bw, FG_PHI_INV, FG_PHI_SCALE);
            if (dw < 1u) dw = 1u;
            if (dw >= bw) dw = bw - 1u;
            fg_i32 sx = bx1 - (fg_i32)dw;
            cx = sx; cy = by0; ax = dw; ay = bh; sx_dir = 1; sy_dir = 1;
            stx = bx1; sty = by0; enx = sx; eny = by1;
            cut = (fg_seg_t){ sx, by0, sx, by1 };
            bx1 = sx;
        } else {
            /* Cut bottom 1/phi: BL quadrant arc from (bx1, by1) -> (bx0, sy), center (bx1, sy) */
            fg_u32 dh = fg_mul_ratio_round(bh, FG_PHI_INV, FG_PHI_SCALE);
            if (dh < 1u) dh = 1u;
            if (dh >= bh) dh = bh - 1u;
            fg_i32 sy = by1 - (fg_i32)dh;
            cx = bx1; cy = sy; ax = bw; ay = dh; sx_dir = -1; sy_dir = 1;
            stx = bx1; sty = by1; enx = bx0; eny = sy;
            cut = (fg_seg_t){ bx0, sy, bx1, sy };
            by1 = sy;
        }

        /* Map canonical coordinates into target rect with optional X/Y mirroring */
        fg_spiral_arc_t *a = &out->arcs[out->narcs++];
        a->cx      = flip_x ? (rx1 - cx) : (rx0 + cx);
        a->cy      = flip_y ? (ry1 - cy) : (ry0 + cy);
        a->rx      = ax;
        a->ry      = ay;
        a->sx_dir  = flip_x ? -sx_dir : sx_dir;
        a->sy_dir  = flip_y ? -sy_dir : sy_dir;
        a->start_x = flip_x ? (rx1 - stx) : (rx0 + stx);
        a->start_y = flip_y ? (ry1 - sty) : (ry0 + sty);
        a->end_x   = flip_x ? (rx1 - enx) : (rx0 + enx);
        a->end_y   = flip_y ? (ry1 - eny) : (ry0 + eny);
        a->cut.x0  = flip_x ? (rx1 - cut.x0) : (rx0 + cut.x0);
        a->cut.y0  = flip_y ? (ry1 - cut.y0) : (ry0 + cut.y0);
        a->cut.x1  = flip_x ? (rx1 - cut.x1) : (rx0 + cut.x1);
        a->cut.y1  = flip_y ? (ry1 - cut.y1) : (ry0 + cut.y1);
    }

    fg_i32 ex = (bx0 + bx1) >> 1;
    fg_i32 ey = (by0 + by1) >> 1;
    out->eye_x = flip_x ? (rx1 - ex) : (rx0 + ex);
    out->eye_y = flip_y ? (ry1 - ey) : (ry0 + ey);
}

/* 6. Compound Curve (Hogarth S-Curve): exact 64-bit integer Bernstein cubic Bezier (0 float!).
 *    Control points in 1/1000 normalized coordinates:
 *      P0=(40, 880), P1=(280, -760), P2=(720, 1760), P3=(960, 120)
 *    Guarantees:
 *      - Strictly monotonic X in [0.04*W .. 0.96*W]
 *      - Y strictly bounded in [0.12*H .. 0.88*H] (zero frame clipping!)
 *      - Smooth upper-left golden crest (~0.266, 0.298), exact center inflection (0.500, 0.500),
 *        and symmetric lower-right golden trough (~0.734, 0.702)! */
void fg_compute_compound_curve(const fg_rect_t *r, fg_curve_geom_t *out) {
    if (!r || !out || r->w < 8u || r->h < 8u) return;
    fg_i64 W = (fg_i64)(r->w - 1u);
    fg_i64 H = (fg_i64)(r->h - 1u);
    fg_i32 x0 = (fg_i32)r->x, y0 = (fg_i32)r->y;
    fg_i32 x1 = x0 + (fg_i32)W, y1 = y0 + (fg_i32)H;

    const fg_i64 N = 64LL;
    const fg_i64 DEN = 262144000LL; /* 64^3 * 1000 */
    const fg_i64 HALF = DEN >> 1;

    fg_i32 best_crest_y = y1, best_crest_x = x0;
    fg_i32 best_trough_y = y0, best_trough_x = x1;

    for (fg_u32 i = 0u; i < FG_CURVE_SAMPLES; i++) {
        fg_i64 t = (fg_i64)i;
        fg_i64 u = N - t;
        fg_i64 w0 = u * u * u;
        fg_i64 w1 = 3LL * u * u * t;
        fg_i64 w2 = 3LL * u * t * t;
        fg_i64 w3 = t * t * t;

        fg_i64 nx = w0 * 40LL  + w1 * 280LL  + w2 * 720LL  + w3 * 960LL;
        fg_i64 ny = w0 * 880LL + w1 * (-760LL) + w2 * 1760LL + w3 * 120LL;

        fg_i32 px = x0 + (fg_i32)((W * nx + HALF) / DEN);
        fg_i32 py = y0 + (fg_i32)((H * ny + HALF) / DEN);
        if (px < x0) px = x0;
        if (px > x1) px = x1;
        if (py < y0) py = y0;
        if (py > y1) py = y1;
        out->x[i] = px;
        out->y[i] = py;

        if (i >= 6u && i <= 28u && py < best_crest_y) {
            best_crest_y = py;
            best_crest_x = px;
        }
        if (i >= 36u && i <= 58u && py >= best_trough_y) {
            best_trough_y = py;
            best_trough_x = px;
        }
    }
    out->crest_x  = best_crest_x;
    out->crest_y  = best_crest_y;
    out->mid_x    = out->x[32];
    out->mid_y    = out->y[32];
    out->trough_x = best_trough_x;
    out->trough_y = best_trough_y;
}

/* 7. Radial (12 spokes every 30 deg from center hub to exact clipped frame boundary, 0 float!) */
void fg_compute_radial(const fg_rect_t *r, fg_radial_geom_t *out) {
    if (!r || !out || r->w < 16u || r->h < 16u) return;
    static const fg_i32 DIR_X[12] = { 1000,  866,  500,    0, -500, -866, -1000, -866, -500,     0,  500,  866 };
    static const fg_i32 DIR_Y[12] = {    0,  500,  866, 1000,  866,  500,     0, -500, -866, -1000, -866, -500 };

    fg_u32 W = r->w - 1u;
    fg_u32 H = r->h - 1u;
    fg_i32 x0 = (fg_i32)r->x, y0 = (fg_i32)r->y;
    fg_i32 x1 = x0 + (fg_i32)W, y1 = y0 + (fg_i32)H;
    fg_i32 cx = x0 + (fg_i32)(W >> 1u);
    fg_i32 cy = y0 + (fg_i32)(H >> 1u);
    fg_u32 min_wh = (W < H) ? W : H;
    fg_u32 hub_r = min_wh / 10u;
    if (hub_r < 6u) hub_r = 6u;

    out->cx = cx;
    out->cy = cy;
    out->hub_r = hub_r;

    for (fg_u32 k = 0u; k < 12u; k++) {
        fg_i32 dx = DIR_X[k], dy = DIR_Y[k];
        fg_i32 adx = (dx < 0) ? -dx : dx;
        fg_i32 ady = (dy < 0) ? -dy : dy;
        fg_i64 sx_lim = (dx > 0) ? (fg_i64)(x1 - cx) : (fg_i64)(cx - x0);
        fg_i64 sy_lim = (dy > 0) ? (fg_i64)(y1 - cy) : (fg_i64)(cy - y0);

        fg_i64 tx = (adx > 0) ? ((sx_lim * 1000LL) / (fg_i64)adx) : 10000000LL;
        fg_i64 ty = (ady > 0) ? ((sy_lim * 1000LL) / (fg_i64)ady) : 10000000LL;
        fg_i64 t_edge = (tx < ty) ? tx : ty;

        fg_i64 sx_off = ((fg_i64)dx * (fg_i64)hub_r + ((dx >= 0) ? 500LL : -500LL)) / 1000LL;
        fg_i64 sy_off = ((fg_i64)dy * (fg_i64)hub_r + ((dy >= 0) ? 500LL : -500LL)) / 1000LL;
        fg_i64 ex_off = ((fg_i64)dx * t_edge + ((dx >= 0) ? 500LL : -500LL)) / 1000LL;
        fg_i64 ey_off = ((fg_i64)dy * t_edge + ((dy >= 0) ? 500LL : -500LL)) / 1000LL;

        fg_i32 p0x = cx + (fg_i32)sx_off, p0y = cy + (fg_i32)sy_off;
        fg_i32 p1x = cx + (fg_i32)ex_off, p1y = cy + (fg_i32)ey_off;
        if (p0x < x0) p0x = x0;
        if (p0x > x1) p0x = x1;
        if (p0y < y0) p0y = y0;
        if (p0y > y1) p0y = y1;
        if (p1x < x0) p1x = x0;
        if (p1x > x1) p1x = x1;
        if (p1y < y0) p1y = y0;
        if (p1y > y1) p1y = y1;
        out->spokes[k] = (fg_seg_t){ p0x, p0y, p1x, p1y };
    }
}

/* =========================================================================
 * HUD-Preserving Porter-Duff Matte Shading (NEON 8-px) & Crisp Hairlines
 * ========================================================================= */

static fg_u16 fg_matte_px16(fg_u32 matte_mode) {
    switch (matte_mode) {
    case FG_MATTE_25:        return 0x0004u; /* A=4/15  (26.7%) */
    case FG_MATTE_50:
    case FG_MATTE_50_THIRDS: return 0x0008u; /* A=8/15  (53.3%) */
    case FG_MATTE_75:        return 0x000Cu; /* A=12/15 (80.0%) */
    case FG_MATTE_100:       return 0x000Fu; /* A=15/15 (100%)  */
    default:                 return 0x0000u;
    }
}

static fg_u32 fg_matte_px32(fg_u32 matte_mode) {
    switch (matte_mode) {
    case FG_MATTE_25:        return 0x40000000u; /* A=64/255  */
    case FG_MATTE_50:
    case FG_MATTE_50_THIRDS: return 0x80000000u; /* A=128/255 */
    case FG_MATTE_75:        return 0xC0000000u; /* A=192/255 */
    case FG_MATTE_100:       return 0xFF000000u; /* A=255/255 */
    default:                 return 0x00000000u;
    }
}

/* Idempotent HUD-preserving `dst_hud OVER black_matte` for 16-bit RGBA4444. */
fg_u16 fg_blend_matte_rgba4444(fg_u16 dst, fg_u16 matte_px) {
    fg_u32 ma = (fg_u32)(matte_px & 0x000Fu);
    if (ma == 0u) return dst;
    if (dst == 0u || dst == matte_px || dst == FG_DUAL_HAIR16 || dst == FG_DUAL_SAFE16) return matte_px;
    fg_u32 da = (fg_u32)(dst & 0x000Fu);
    if (da == 0x000Fu) return dst;
    if ((dst & 0xFFF0u) == 0u) {
        return (da >= ma) ? dst : matte_px;
    }
    fg_u32 w_dst  = da * 15u;
    fg_u32 oa_225 = w_dst + ma * (15u - da);
    fg_u32 oa4    = (oa_225 + 7u) / 15u;
    if (oa4 > 15u) oa4 = 15u;
    fg_u32 half = oa_225 >> 1u;
    fg_u32 dr = (((fg_u32)(dst >> 12u) & 0xFu) * w_dst + half) / oa_225;
    fg_u32 dg = (((fg_u32)(dst >>  8u) & 0xFu) * w_dst + half) / oa_225;
    fg_u32 db = (((fg_u32)(dst >>  4u) & 0xFu) * w_dst + half) / oa_225;
    if (dr > 15u) dr = 15u;
    if (dg > 15u) dg = 15u;
    if (db > 15u) db = 15u;
    return (fg_u16)((dr << 12u) | (dg << 8u) | (db << 4u) | oa4);
}

fg_u32 fg_blend_matte_abgr8888(fg_u32 dst, fg_u32 matte_px) {
    fg_u32 ma = (matte_px >> 24u) & 0xFFu;
    if (ma == 0u) return dst;
    if (dst == 0u || dst == matte_px || dst == FG_DUAL_HAIR32 || dst == FG_DUAL_SAFE32) return matte_px;
    fg_u32 da = (dst >> 24u) & 0xFFu;
    if (da == 0xFFu) return dst;
    if ((dst & 0x00FFFFFFu) == 0u) {
        return (da >= ma) ? dst : matte_px;
    }
    fg_u32 w_dst  = da * 255u;
    fg_u32 oa_den = w_dst + ma * (255u - da);
    fg_u32 oa8    = (oa_den + 127u) / 255u;
    if (oa8 > 255u) oa8 = 255u;
    fg_u32 half = oa_den >> 1u;
    fg_u32 dr = ((dst & 0xFFu) * w_dst + half) / oa_den;
    fg_u32 dg = (((dst >> 8u) & 0xFFu) * w_dst + half) / oa_den;
    fg_u32 db = (((dst >> 16u) & 0xFFu) * w_dst + half) / oa_den;
    if (dr > 255u) dr = 255u;
    if (dg > 255u) dg = 255u;
    if (db > 255u) db = 255u;
    return (oa8 << 24u) | (db << 16u) | (dg << 8u) | dr;
}

static void fg_fill_matte_rect(
    void *dst_virt, fg_u32 bmp_w, fg_u32 bmp_h, fg_u32 rowpx, fg_u32 fmt,
    fg_u32 rx0, fg_u32 ry0, fg_u32 rx1, fg_u32 ry1, fg_u32 matte_mode)
{
    if (rx0 >= rx1 || ry0 >= ry1) return;
    if (rx1 > bmp_w) rx1 = bmp_w;
    if (ry1 > bmp_h) ry1 = bmp_h;

    if (fmt == 1u) {
        fg_u16 m16 = fg_matte_px16(matte_mode);
        if (m16 == 0u) return;
        fg_u16 *dst16 = (fg_u16 *)dst_virt;
#ifdef __ARM_NEON
        const uint16x8_t vzero  = vdupq_n_u16(0u);
        const uint16x8_t vmatte = vdupq_n_u16(m16);
#endif
        for (fg_u32 y = ry0; y < ry1; y++) {
            fg_u16 *row = dst16 + y * rowpx;
            fg_u32 x = rx0;
#ifdef __ARM_NEON
            for (; x + 8u <= rx1; x += 8u) {
                uint16x8_t vdst = vld1q_u16(row + x);
                uint16x8_t zmask = vorrq_u16(vceqq_u16(vdst, vzero), vceqq_u16(vdst, vmatte));
                if (vminvq_u16(zmask) == 0xFFFFu) {
                    vst1q_u16(row + x, vmatte); /* >95% of chunks: 8 px in 1 store! */
                } else {
                    for (fg_u32 k = 0u; k < 8u; k++) {
                        row[x + k] = fg_blend_matte_rgba4444(row[x + k], m16);
                    }
                }
            }
#endif
            for (; x < rx1; x++) {
                row[x] = fg_blend_matte_rgba4444(row[x], m16);
            }
        }
    } else if (fmt == 2u) {
        fg_u32 m32 = fg_matte_px32(matte_mode);
        if (m32 == 0u) return;
        fg_u32 *dst32 = (fg_u32 *)dst_virt;
        for (fg_u32 y = ry0; y < ry1; y++) {
            fg_u32 *row = dst32 + y * rowpx;
            for (fg_u32 x = rx0; x < rx1; x++) {
                row[x] = fg_blend_matte_abgr8888(row[x], m32);
            }
        }
    }
}

/* Plot opaque frame-guide hairline ONLY over transparent video, matte, or our own composition grid. */
static inline void fg_plot_under_hud(
    void *dst_virt, fg_u32 bmp_w, fg_u32 bmp_h, fg_u32 rowpx, fg_u32 fmt,
    fg_u32 x, fg_u32 y, fg_u16 col16, fg_u32 col32, fg_u16 matte16, fg_u32 matte32)
{
    if (x >= bmp_w || y >= bmp_h) return;
    if (fmt == 1u) {
        fg_u16 *p = (fg_u16 *)dst_virt + y * rowpx + x;
        fg_u16 d = *p;
        if (d == 0u || (matte16 != 0u && d == matte16) ||
            d == FG_GRID_SHD16 || d == FG_GRID_SEC16 || d == FG_GRID_PRI16 || d == FG_GRID_ACC16 ||
            d == FG_DUAL_HAIR16 || d == FG_DUAL_SAFE16 ||
            ((d & 0xFFF0u) == 0u && (d & 0x000Fu) < 0x000Fu)) {
            *p = col16;
        }
    } else if (fmt == 2u) {
        fg_u32 *p = (fg_u32 *)dst_virt + y * rowpx + x;
        fg_u32 d = *p;
        if (d == 0u || (matte32 != 0u && d == matte32) ||
            d == FG_GRID_SHD32 || d == FG_GRID_SEC32 || d == FG_GRID_PRI32 || d == FG_GRID_ACC32 ||
            d == FG_DUAL_HAIR32 || d == FG_DUAL_SAFE32 ||
            ((d & 0x00FFFFFFu) == 0u && ((d >> 24u) & 0xFFu) < 0xFFu)) {
            *p = col32;
        }
    }
}

/* Plot subtle 27-33% alpha Dual-Delivery creator safe hairline (NEVER overwrites Sony HUD, REC Tally, or Grids!) */
static inline void fg_plot_dual_hairline(
    void *dst_virt, fg_u32 bmp_w, fg_u32 bmp_h, fg_u32 rowpx, fg_u32 fmt,
    fg_u32 x, fg_u32 y, fg_u16 col16, fg_u32 col32, fg_u16 matte16, fg_u32 matte32)
{
    if (x >= bmp_w || y >= bmp_h) return;
    if (fmt == 1u) {
        fg_u16 *p = (fg_u16 *)dst_virt + y * rowpx + x;
        fg_u16 d = *p;
        if (d == 0u || (matte16 != 0u && d == matte16) || d == FG_DUAL_HAIR16 || d == FG_DUAL_SAFE16) {
            *p = col16;
        }
    } else if (fmt == 2u) {
        fg_u32 *p = (fg_u32 *)dst_virt + y * rowpx + x;
        fg_u32 d = *p;
        if (d == 0u || (matte32 != 0u && d == matte32) || d == FG_DUAL_HAIR32 || d == FG_DUAL_SAFE32) {
            *p = col32;
        }
    }
}

/* Layered idempotent Composition Grid pixel plotter (NEVER overwrites Sony HUD glyphs!):
 *   layer 0 = dark contrast shadow (writes ONLY over transparent video d==0)
 *   layer 1 = secondary guide line (writes over d==0, shadow, matte)
 *   layer 2 = primary golden/ivory line (writes over d==0, shadow, matte, secondary)
 *   layer 3 = focal power-point accent (writes over d==0, shadow, matte, secondary, primary) */
typedef struct {
    void     *dst;
    fg_u32    bmp_w, bmp_h, rowpx, fmt;
    fg_u16    m16;
    fg_u32    m32;
    fg_rect_t clip;
} fg_canvas_t;

static inline void fg_grid_plot(const fg_canvas_t *cv, fg_i32 ix, fg_i32 iy, fg_u32 layer) {
    if (ix < (fg_i32)cv->clip.x || iy < (fg_i32)cv->clip.y) return;
    fg_u32 x = (fg_u32)ix, y = (fg_u32)iy;
    if (x >= cv->clip.x + cv->clip.w || y >= cv->clip.y + cv->clip.h) return;
    if (x >= cv->bmp_w || y >= cv->bmp_h) return;

    if (cv->fmt == 1u) {
        fg_u16 *p = (fg_u16 *)cv->dst + y * cv->rowpx + x;
        fg_u16 d = *p;
        if (layer == 0u) {
            if (d == 0u) *p = FG_GRID_SHD16;
            return;
        }
        int ok = (d == 0u || d == FG_GRID_SHD16 || (cv->m16 != 0u && d == cv->m16) ||
                  ((d & 0xFFF0u) == 0u && (d & 0x000Fu) < 0x000Fu));
        if (layer == 1u) {
            if (ok) *p = FG_GRID_SEC16;
        } else if (layer == 2u) {
            if (ok || d == FG_GRID_SEC16) *p = FG_GRID_PRI16;
        } else {
            if (ok || d == FG_GRID_SEC16 || d == FG_GRID_PRI16) *p = FG_GRID_ACC16;
        }
    } else if (cv->fmt == 2u) {
        fg_u32 *p = (fg_u32 *)cv->dst + y * cv->rowpx + x;
        fg_u32 d = *p;
        if (layer == 0u) {
            if (d == 0u) *p = FG_GRID_SHD32;
            return;
        }
        int ok = (d == 0u || d == FG_GRID_SHD32 || (cv->m32 != 0u && d == cv->m32) ||
                  ((d & 0x00FFFFFFu) == 0u && ((d >> 24u) & 0xFFu) < 0xFFu));
        if (layer == 1u) {
            if (ok) *p = FG_GRID_SEC32;
        } else if (layer == 2u) {
            if (ok || d == FG_GRID_SEC32) *p = FG_GRID_PRI32;
        } else {
            if (ok || d == FG_GRID_SEC32 || d == FG_GRID_PRI32) *p = FG_GRID_ACC32;
        }
    }
}

/* Pure integer Bresenham line with optional 1px (x+1, y+1) dark drop-shadow pass & optional dashing */
static void fg_draw_line_pass(
    const fg_canvas_t *cv, fg_i32 x0, fg_i32 y0, fg_i32 x1, fg_i32 y1,
    fg_u32 layer, fg_u32 dash_period, fg_u32 shadow_pass)
{
    fg_i32 dx = (x1 >= x0) ? (x1 - x0) : (x0 - x1);
    fg_i32 sx = (x0 < x1) ? 1 : -1;
    fg_i32 dy = -((y1 >= y0) ? (y1 - y0) : (y0 - y1));
    fg_i32 sy = (y0 < y1) ? 1 : -1;
    fg_i32 err = dx + dy;
    fg_i32 x = x0, y = y0;
    fg_i32 sh = shadow_pass ? 1 : 0;
    fg_u32 pl = shadow_pass ? 0u : layer;

    for (fg_u32 step = 0u; step < 4096u; step++) {
        if (dash_period == 0u || ((step % dash_period) < (dash_period >> 1u))) {
            fg_grid_plot(cv, x + sh, y + sh, pl);
        }
        if (x == x1 && y == y1) break;
        fg_i32 e2 = err << 1;
        if (e2 >= dy) { err += dy; x += sx; }
        if (e2 <= dx) { err += dx; y += sy; }
    }
}

/* Exact 64-bit integer Midpoint Quarter-Ellipse (0 float, 0 trig, 8-connected, exact endpoints!) */
static void fg_draw_quarter_ellipse_pass(
    const fg_canvas_t *cv, const fg_spiral_arc_t *arc, fg_u32 layer, fg_u32 shadow_pass)
{
    fg_u32 a = arc->rx, b = arc->ry;
    fg_i32 sh = shadow_pass ? 1 : 0;
    fg_u32 pl = shadow_pass ? 0u : layer;

    if (a < 2u || b < 2u) {
        fg_draw_line_pass(cv, arc->start_x, arc->start_y, arc->end_x, arc->end_y, layer, 0u, shadow_pass);
        return;
    }

    fg_i64 a2 = (fg_i64)a * (fg_i64)a;
    fg_i64 b2 = (fg_i64)b * (fg_i64)b;
    fg_i64 x = 0, y = (fg_i64)b;
    fg_i64 px = 0;
    fg_i64 py = 2LL * a2 * y;

    /* Region 1: |slope| < 1 (2*b^2*x < 2*a^2*y) */
    fg_i64 d1 = 4LL * b2 - 4LL * a2 * (fg_i64)b + a2;
    fg_grid_plot(cv, arc->cx + arc->sx_dir * (fg_i32)x + sh, arc->cy + arc->sy_dir * (fg_i32)y + sh, pl);

    while (px < py && x < (fg_i64)a && y > 0) {
        x++;
        px += 2LL * b2;
        if (d1 < 0) {
            d1 += 4LL * px + 4LL * b2;
        } else {
            y--;
            py -= 2LL * a2;
            d1 += 4LL * px + 4LL * b2 - 4LL * py;
        }
        fg_grid_plot(cv, arc->cx + arc->sx_dir * (fg_i32)x + sh, arc->cy + arc->sy_dir * (fg_i32)y + sh, pl);
    }

    /* Region 2: |slope| >= 1 down to y == 0 */
    fg_i64 d2 = b2 * (2LL * x + 1LL) * (2LL * x + 1LL) +
                4LL * a2 * (y - 1LL) * (y - 1LL) - 4LL * a2 * b2;
    while (y > 0) {
        y--;
        py -= 2LL * a2;
        if (d2 > 0) {
            d2 += 4LL * a2 - 4LL * py;
        } else {
            if (x < (fg_i64)a) {
                x++;
                px += 2LL * b2;
            }
            d2 += 4LL * px + 4LL * a2 - 4LL * py;
        }
        fg_grid_plot(cv, arc->cx + arc->sx_dir * (fg_i32)x + sh, arc->cy + arc->sy_dir * (fg_i32)y + sh, pl);
    }

    /* Finish exact horizontal endpoint if extreme eccentricity left x < a */
    while (x < (fg_i64)a) {
        x++;
        fg_grid_plot(cv, arc->cx + arc->sx_dir * (fg_i32)x + sh, arc->cy + sh, pl);
    }
}

/* Subtle 5px Leica gold crosshair tick at key composition power points */
static void fg_draw_power_tick(const fg_canvas_t *cv, fg_i32 cx, fg_i32 cy, fg_i32 arm) {
    for (fg_i32 k = -arm; k <= arm; k++) {
        fg_grid_plot(cv, cx + k + 1, cy + 1, 0u);
        fg_grid_plot(cv, cx + 1, cy + k + 1, 0u);
    }
    for (fg_i32 k = -arm; k <= arm; k++) {
        fg_grid_plot(cv, cx + k, cy, 3u);
        fg_grid_plot(cv, cx, cy + k, 3u);
    }
}

/* Compact 2-pass helpers: monotonic layer priority (0<1<2<3) guarantees 100% 5x bit-idempotency! */
static void fg_draw_seg2(
    const fg_canvas_t *cv, fg_i32 x0, fg_i32 y0, fg_i32 x1, fg_i32 y1,
    fg_u32 layer, fg_u32 dash_period)
{
    fg_draw_line_pass(cv, x0, y0, x1, y1, layer, dash_period, 1u);
    fg_draw_line_pass(cv, x0, y0, x1, y1, layer, dash_period, 0u);
}

static void fg_draw_rect2(
    const fg_canvas_t *cv, fg_i32 rx0, fg_i32 ry0, fg_i32 rx1, fg_i32 ry1,
    fg_u32 layer, fg_u32 dash_period)
{
    fg_draw_seg2(cv, rx0, ry0, rx1, ry0, layer, dash_period);
    fg_draw_seg2(cv, rx0, ry1, rx1, ry1, layer, dash_period);
    fg_draw_seg2(cv, rx0, ry0, rx0, ry1, layer, dash_period);
    fg_draw_seg2(cv, rx1, ry0, rx1, ry1, layer, dash_period);
}

static void fg_draw_ellipse2(
    const fg_canvas_t *cv, fg_i32 cx, fg_i32 cy, fg_u32 rx, fg_u32 ry, fg_u32 layer)
{
    static const fg_i32 QS[4][2] = { { 1, 1 }, { -1, 1 }, { -1, -1 }, { 1, -1 } };
    if (rx < 2u || ry < 2u) return;
    for (fg_u32 p = 0u; p < 2u; p++) {
        fg_u32 sh = (p == 0u) ? 1u : 0u;
        for (fg_u32 q = 0u; q < 4u; q++) {
            fg_spiral_arc_t arc;
            arc.cx = cx; arc.cy = cy; arc.rx = rx; arc.ry = ry;
            arc.sx_dir = QS[q][0]; arc.sy_dir = QS[q][1];
            arc.start_x = cx; arc.start_y = cy + arc.sy_dir * (fg_i32)ry;
            arc.end_x   = cx + arc.sx_dir * (fg_i32)rx; arc.end_y = cy;
            arc.cut = (fg_seg_t){ 0, 0, 0, 0 };
            fg_draw_quarter_ellipse_pass(cv, &arc, layer, sh);
        }
    }
}

/* Render active Composition Grid (all 23 Master Atlas presets) inside lay.grid_rect! */
static void fg_render_composition_grid(
    void *dst_virt, fg_u32 bmp_w, fg_u32 bmp_h, fg_u32 rowpx, fg_u32 fmt,
    const fg_rect_t *r, fg_u32 grid_mode, fg_u16 m16, fg_u32 m32)
{
    if (!r || r->w < 16u || r->h < 16u || grid_mode == FG_GRID_OFF || grid_mode >= FG_NGRIDS) return;

    fg_canvas_t cv;
    cv.dst   = dst_virt;
    cv.bmp_w = bmp_w;
    cv.bmp_h = bmp_h;
    cv.rowpx = rowpx;
    cv.fmt   = fmt;
    cv.m16   = m16;
    cv.m32   = m32;
    cv.clip  = *r;

    fg_u32 W  = r->w - 1u;
    fg_u32 H  = r->h - 1u;
    fg_i32 x0 = (fg_i32)r->x, y0 = (fg_i32)r->y;
    fg_i32 x1 = x0 + (fg_i32)W;
    fg_i32 y1 = y0 + (fg_i32)H;
    fg_i32 cx = x0 + (fg_i32)(W >> 1u);
    fg_i32 cy = y0 + (fg_i32)(H >> 1u);
    fg_u32 min_wh = (W < H) ? W : H;

    fg_phi_geom_t phi;
    fg_compute_phi_grid(r, &phi);
    fg_i32 pvx1 = (fg_i32)phi.vx1, pvx2 = (fg_i32)phi.vx2;
    fg_i32 phy1 = (fg_i32)phi.hy1, phy2 = (fg_i32)phi.hy2;

    switch (grid_mode) {
    case FG_GRID_THIRDS: {
        fg_i32 vx1 = (fg_i32)(r->x + r->w / 3u);
        fg_i32 vx2 = (fg_i32)(r->x + (r->w * 2u) / 3u);
        fg_i32 hy1 = (fg_i32)(r->y + r->h / 3u);
        fg_i32 hy2 = (fg_i32)(r->y + (r->h * 2u) / 3u);
        fg_draw_seg2(&cv, vx1, y0, vx1, y1, 2u, 0u);
        fg_draw_seg2(&cv, vx2, y0, vx2, y1, 2u, 0u);
        fg_draw_seg2(&cv, x0, hy1, x1, hy1, 2u, 0u);
        fg_draw_seg2(&cv, x0, hy2, x1, hy2, 2u, 0u);
        fg_draw_power_tick(&cv, vx1, hy1, 3);
        fg_draw_power_tick(&cv, vx2, hy1, 3);
        fg_draw_power_tick(&cv, vx1, hy2, 3);
        fg_draw_power_tick(&cv, vx2, hy2, 3);
        break;
    }
    case FG_GRID_GOLDEN_SECTION: {
        fg_draw_seg2(&cv, pvx1, y0, pvx1, y1, 2u, 0u);
        fg_draw_seg2(&cv, pvx2, y0, pvx2, y1, 2u, 0u);
        fg_draw_seg2(&cv, x0, phy1, x1, phy1, 2u, 0u);
        fg_draw_seg2(&cv, x0, phy2, x1, phy2, 2u, 0u);
        fg_draw_power_tick(&cv, pvx1, phy1, 4);
        fg_draw_power_tick(&cv, pvx2, phy1, 4);
        fg_draw_power_tick(&cv, pvx1, phy2, 4);
        fg_draw_power_tick(&cv, pvx2, phy2, 4);
        break;
    }
    case FG_GRID_SPIRAL_R:
    case FG_GRID_SPIRAL_L: {
        fg_spiral_geom_t sp;
        fg_compute_fibonacci_spiral(r, (grid_mode == FG_GRID_SPIRAL_L) ? 1u : 0u, &sp);
        fg_u32 ncuts = (sp.narcs < 4u) ? sp.narcs : 4u;
        for (fg_u32 k = 0u; k < ncuts; k++) {
            const fg_seg_t *c = &sp.arcs[k].cut;
            fg_draw_seg2(&cv, c->x0, c->y0, c->x1, c->y1, 1u, 6u);
        }
        for (fg_u32 p = 0u; p < 2u; p++) {
            fg_u32 sh = (p == 0u) ? 1u : 0u;
            for (fg_u32 k = 0u; k < sp.narcs; k++) {
                fg_draw_quarter_ellipse_pass(&cv, &sp.arcs[k], 2u, sh);
            }
        }
        fg_draw_power_tick(&cv, sp.eye_x, sp.eye_y, 3);
        break;
    }
    case FG_GRID_FIB_MATRIX: {
        /* Recursive nested golden-rectangle Fibonacci subdivision grid + outer Phi^2 sub-grid */
        fg_i32 vx_a = x0 + (fg_i32)fg_mul_ratio_round(W, 236068ULL, FG_PHI_SCALE); /* 1/phi^3 = 0.236068 */
        fg_i32 vx_b = x0 + (fg_i32)fg_mul_ratio_round(W, 763932ULL, FG_PHI_SCALE); /* 1 - 0.236068 */
        fg_i32 hy_a = y0 + (fg_i32)fg_mul_ratio_round(H, 236068ULL, FG_PHI_SCALE);
        fg_i32 hy_b = y0 + (fg_i32)fg_mul_ratio_round(H, 763932ULL, FG_PHI_SCALE);
        fg_draw_seg2(&cv, vx_a, y0, vx_a, y1, 1u, 6u);
        fg_draw_seg2(&cv, vx_b, y0, vx_b, y1, 1u, 6u);
        fg_draw_seg2(&cv, x0, hy_a, x1, hy_a, 1u, 6u);
        fg_draw_seg2(&cv, x0, hy_b, x1, hy_b, 1u, 6u);

        fg_spiral_geom_t sp;
        fg_compute_fibonacci_spiral(r, 0u, &sp);
        fg_u32 ncuts = (sp.narcs < 6u) ? sp.narcs : 6u;
        for (fg_u32 k = 0u; k < ncuts; k++) {
            const fg_seg_t *c = &sp.arcs[k].cut;
            fg_draw_seg2(&cv, c->x0, c->y0, c->x1, c->y1, 2u, 0u);
        }
        fg_draw_seg2(&cv, pvx1, y0, pvx1, y1, 2u, 0u);
        fg_draw_seg2(&cv, pvx2, y0, pvx2, y1, 2u, 0u);
        fg_draw_seg2(&cv, x0, phy1, x1, phy1, 2u, 0u);
        fg_draw_seg2(&cv, x0, phy2, x1, phy2, 2u, 0u);
        fg_draw_power_tick(&cv, pvx1, phy1, 3);
        fg_draw_power_tick(&cv, pvx2, phy1, 3);
        fg_draw_power_tick(&cv, pvx1, phy2, 3);
        fg_draw_power_tick(&cv, pvx2, phy2, 3);
        fg_draw_power_tick(&cv, sp.eye_x, sp.eye_y, 3);
        break;
    }
    case FG_GRID_DYN_SYM: {
        fg_dyn_sym_geom_t ds;
        fg_compute_dynamic_symmetry(r, &ds);
        for (fg_u32 k = 0u; k < 4u; k++) {
            fg_draw_seg2(&cv, ds.recip[k].x0, ds.recip[k].y0, ds.recip[k].x1, ds.recip[k].y1, 1u, 0u);
        }
        fg_draw_seg2(&cv, ds.baroque.x0, ds.baroque.y0, ds.baroque.x1, ds.baroque.y1, 2u, 0u);
        fg_draw_seg2(&cv, ds.sinister.x0, ds.sinister.y0, ds.sinister.x1, ds.sinister.y1, 2u, 0u);
        fg_gold_tri_geom_t gt_r, gt_l;
        fg_compute_golden_triangle(r, 0u, &gt_r);
        fg_compute_golden_triangle(r, 1u, &gt_l);
        fg_draw_power_tick(&cv, gt_r.foot_x[0], gt_r.foot_y[0], 3);
        fg_draw_power_tick(&cv, gt_r.foot_x[1], gt_r.foot_y[1], 3);
        fg_draw_power_tick(&cv, gt_l.foot_x[0], gt_l.foot_y[0], 3);
        fg_draw_power_tick(&cv, gt_l.foot_x[1], gt_l.foot_y[1], 3);
        break;
    }
    case FG_GRID_DIAG_PHI: {
        fg_diag_phi_geom_t dp;
        fg_compute_diag_phi(r, &dp);
        for (fg_u32 k = 0u; k < 8u; k++) {
            fg_draw_seg2(&cv, dp.diag[k].x0, dp.diag[k].y0, dp.diag[k].x1, dp.diag[k].y1, 2u, 0u);
        }
        fg_draw_power_tick(&cv, (fg_i32)dp.px[0], (fg_i32)dp.py[0], 4);
        fg_draw_power_tick(&cv, (fg_i32)dp.px[1], (fg_i32)dp.py[0], 4);
        fg_draw_power_tick(&cv, (fg_i32)dp.px[0], (fg_i32)dp.py[1], 4);
        fg_draw_power_tick(&cv, (fg_i32)dp.px[1], (fg_i32)dp.py[1], 4);
        break;
    }
    case FG_GRID_GOLD_TRI_R:
    case FG_GRID_GOLD_TRI_L: {
        fg_gold_tri_geom_t gt;
        fg_compute_golden_triangle(r, (grid_mode == FG_GRID_GOLD_TRI_L) ? 1u : 0u, &gt);
        fg_draw_seg2(&cv, gt.perp[0].x0, gt.perp[0].y0, gt.perp[0].x1, gt.perp[0].y1, 2u, 0u);
        fg_draw_seg2(&cv, gt.perp[1].x0, gt.perp[1].y0, gt.perp[1].x1, gt.perp[1].y1, 2u, 0u);
        fg_draw_seg2(&cv, gt.main_diag.x0, gt.main_diag.y0, gt.main_diag.x1, gt.main_diag.y1, 2u, 0u);
        fg_draw_power_tick(&cv, gt.foot_x[0], gt.foot_y[0], 4);
        fg_draw_power_tick(&cv, gt.foot_x[1], gt.foot_y[1], 4);
        break;
    }
    case FG_GRID_HARM_TRI: {
        /* Renaissance / Hambidge Harmonious Triangles: Baroque + Sinister + 4 perpendicular triangle ribs + midpoint apexes */
        fg_gold_tri_geom_t gt_r, gt_l;
        fg_compute_golden_triangle(r, 0u, &gt_r);
        fg_compute_golden_triangle(r, 1u, &gt_l);
        /* Nested midpoint-apex harmonious triangles in secondary warm gold */
        fg_draw_seg2(&cv, x0, y1, cx, y0, 1u, 0u);
        fg_draw_seg2(&cv, x1, y1, cx, y0, 1u, 0u);
        fg_draw_seg2(&cv, x0, y0, cx, y1, 1u, 0u);
        fg_draw_seg2(&cv, x1, y0, cx, y1, 1u, 0u);
        /* Both main diagonals & all 4 exact 90-deg internal harmonious triangle legs in primary */
        fg_draw_seg2(&cv, gt_r.perp[0].x0, gt_r.perp[0].y0, gt_r.perp[0].x1, gt_r.perp[0].y1, 2u, 0u);
        fg_draw_seg2(&cv, gt_r.perp[1].x0, gt_r.perp[1].y0, gt_r.perp[1].x1, gt_r.perp[1].y1, 2u, 0u);
        fg_draw_seg2(&cv, gt_l.perp[0].x0, gt_l.perp[0].y0, gt_l.perp[0].x1, gt_l.perp[0].y1, 2u, 0u);
        fg_draw_seg2(&cv, gt_l.perp[1].x0, gt_l.perp[1].y0, gt_l.perp[1].x1, gt_l.perp[1].y1, 2u, 0u);
        fg_draw_seg2(&cv, gt_r.main_diag.x0, gt_r.main_diag.y0, gt_r.main_diag.x1, gt_r.main_diag.y1, 2u, 0u);
        fg_draw_seg2(&cv, gt_l.main_diag.x0, gt_l.main_diag.y0, gt_l.main_diag.x1, gt_l.main_diag.y1, 2u, 0u);
        fg_draw_power_tick(&cv, gt_r.foot_x[0], gt_r.foot_y[0], 3);
        fg_draw_power_tick(&cv, gt_r.foot_x[1], gt_r.foot_y[1], 3);
        fg_draw_power_tick(&cv, gt_l.foot_x[0], gt_l.foot_y[0], 3);
        fg_draw_power_tick(&cv, gt_l.foot_x[1], gt_l.foot_y[1], 3);
        fg_draw_power_tick(&cv, cx, cy, 3);
        break;
    }
    case FG_GRID_COMPOUND_S: {
        fg_curve_geom_t sc;
        fg_compute_compound_curve(r, &sc);
        /* Subtle dashed center horizon & baroque inflection guide in secondary gold */
        fg_draw_seg2(&cv, x0, cy, x1, cy, 1u, 8u);
        fg_draw_seg2(&cv, x0, y1, x1, y0, 1u, 10u);
        /* Graceful Hogarth S-curve primary spline */
        for (fg_u32 i = 0u; i + 1u < FG_CURVE_SAMPLES; i++) {
            fg_draw_seg2(&cv, sc.x[i], sc.y[i], sc.x[i + 1u], sc.y[i + 1u], 2u, 0u);
        }
        fg_draw_power_tick(&cv, sc.crest_x,  sc.crest_y,  4);
        fg_draw_power_tick(&cv, sc.mid_x,    sc.mid_y,    3);
        fg_draw_power_tick(&cv, sc.trough_x, sc.trough_y, 4);
        break;
    }
    case FG_GRID_PYRAMID: {
        /* Classic stable pyramid from top-center apex (cx, y0) to lower corners + internal golden horizon */
        fg_draw_seg2(&cv, cx, y0, cx, y1, 1u, 8u); /* vertical symmetry axis */
        /* Internal golden horizon at phy2 clipped cleanly to pyramid legs */
        fg_i32 half_span2 = (fg_i32)(((fg_i64)(W >> 1u) * (fg_i64)(phy2 - y0) + (fg_i64)(H >> 1u)) / (fg_i64)H);
        fg_i32 half_span1 = (fg_i32)(((fg_i64)(W >> 1u) * (fg_i64)(phy1 - y0) + (fg_i64)(H >> 1u)) / (fg_i64)H);
        fg_draw_seg2(&cv, cx - half_span1, phy1, cx + half_span1, phy1, 1u, 6u);
        fg_draw_seg2(&cv, cx - half_span2, phy2, cx + half_span2, phy2, 2u, 0u);
        /* Primary pyramid legs */
        fg_draw_seg2(&cv, cx, y0, x0, y1, 2u, 0u);
        fg_draw_seg2(&cv, cx, y0, x1, y1, 2u, 0u);
        fg_draw_seg2(&cv, x0, y1, x1, y1, 1u, 0u);
        fg_draw_power_tick(&cv, cx, y0 + 2, 4);
        fg_draw_power_tick(&cv, cx, phy2, 3);
        break;
    }
    case FG_GRID_CIRCULAR: {
        /* Inscribed golden medallion circle + inner Phi-scaled circle + cardinal balance ticks */
        fg_u32 r_out = (min_wh * 46u) / 100u;
        if (r_out < 6u) r_out = 6u;
        fg_u32 r_in = fg_mul_ratio_round(r_out, FG_PHI_INV, FG_PHI_SCALE);
        if (r_in >= 4u) {
            fg_draw_ellipse2(&cv, cx, cy, r_in, r_in, 1u);
        }
        fg_draw_ellipse2(&cv, cx, cy, r_out, r_out, 2u);
        fg_draw_power_tick(&cv, cx, cy, 4);
        fg_draw_power_tick(&cv, cx - (fg_i32)r_out, cy, 2);
        fg_draw_power_tick(&cv, cx + (fg_i32)r_out, cy, 2);
        fg_draw_power_tick(&cv, cx, cy - (fg_i32)r_out, 2);
        fg_draw_power_tick(&cv, cx, cy + (fg_i32)r_out, 2);
        break;
    }
    case FG_GRID_L_ARRANGEMENT: {
        /* Classic L-composition anchor: strong vertical left column (1/3) + horizontal lower base (2/3) */
        fg_i32 lx = x0 + (fg_i32)(W / 3u);
        fg_i32 ly = y0 + (fg_i32)((H * 2u) / 3u);
        /* Subtle secondary dashed extensions inside the L mass */
        fg_draw_seg2(&cv, lx, ly, lx, y1, 1u, 6u);
        fg_draw_seg2(&cv, x0, ly, lx, ly, 1u, 6u);
        /* Primary L-frame anchor lines framing the open upper-right composition zone */
        fg_draw_seg2(&cv, lx, y0, lx, ly, 2u, 0u);
        fg_draw_seg2(&cv, lx, ly, x1, ly, 2u, 0u);
        /* Secondary outer L-mass spine guide */
        fg_i32 sx = x0 + (fg_i32)(W / 6u);
        fg_i32 sy = y1 - (fg_i32)(H / 6u);
        fg_draw_seg2(&cv, sx, y0 + (fg_i32)(H / 12u), sx, sy, 1u, 8u);
        fg_draw_seg2(&cv, sx, sy, x1 - (fg_i32)(W / 12u), sy, 1u, 8u);
        /* Crisp elbow focus tick + open-window center tick */
        fg_draw_power_tick(&cv, lx, ly, 4);
        fg_draw_power_tick(&cv, (lx + x1) >> 1, (y0 + ly) >> 1, 3);
        break;
    }
    case FG_GRID_RADIAL: {
        fg_radial_geom_t rad;
        fg_compute_radial(r, &rad);
        for (fg_u32 k = 0u; k < 12u; k++) {
            fg_u32 lay = ((k % 3u) == 0u) ? 2u : 1u; /* Cardinal spokes primary, 30/60 deg spokes warm gold */
            /* Actually draw primary on all 12 or alternate: let's make all 12 crisp (alternating 2u / 1u gives clear compass hierarchy!) */
            fg_draw_seg2(&cv, rad.spokes[k].x0, rad.spokes[k].y0, rad.spokes[k].x1, rad.spokes[k].y1, lay, 0u);
        }
        fg_draw_ellipse2(&cv, rad.cx, rad.cy, rad.hub_r, rad.hub_r, 2u);
        fg_draw_power_tick(&cv, rad.cx, rad.cy, 3);
        break;
    }
    case FG_GRID_DIAGONAL: {
        /* Classic corner-to-corner X diagonals (primary) + Edwin Westhoff 45-deg corner diagonals (secondary) */
        fg_i32 s = (fg_i32)min_wh;
        fg_draw_seg2(&cv, x0, y0, x0 + s, y0 + s, 1u, 0u);
        fg_draw_seg2(&cv, x1, y0, x1 - s, y0 + s, 1u, 0u);
        fg_draw_seg2(&cv, x0, y1, x0 + s, y1 - s, 1u, 0u);
        fg_draw_seg2(&cv, x1, y1, x1 - s, y1 - s, 1u, 0u);
        fg_draw_seg2(&cv, x0, y0, x1, y1, 2u, 0u);
        fg_draw_seg2(&cv, x1, y0, x0, y1, 2u, 0u);
        fg_draw_power_tick(&cv, cx, cy, 4);
        break;
    }
    case FG_GRID_V_ARRANGEMENT: {
        /* Inverted pyramid / V-shape converging from upper corners to lower-center focal vertex + inner V balance */
        fg_i32 in_dx = (fg_i32)(W / 6u);
        fg_i32 in_vy = y0 + (fg_i32)((H * 78u) / 100u);
        fg_draw_seg2(&cv, cx, y0, cx, y1, 1u, 8u);
        fg_draw_seg2(&cv, x0 + in_dx, y0, cx, in_vy, 1u, 0u);
        fg_draw_seg2(&cv, x1 - in_dx, y0, cx, in_vy, 1u, 0u);
        /* Upper golden horizon clipped cleanly inside primary V */
        fg_i32 v_span = (fg_i32)(((fg_i64)(W >> 1u) * (fg_i64)(y1 - phy1) + (fg_i64)(H >> 1u)) / (fg_i64)H);
        fg_draw_seg2(&cv, cx - v_span, phy1, cx + v_span, phy1, 1u, 6u);
        /* Primary V-legs */
        fg_draw_seg2(&cv, x0, y0, cx, y1, 2u, 0u);
        fg_draw_seg2(&cv, x1, y0, cx, y1, 2u, 0u);
        fg_draw_power_tick(&cv, cx, y1 - 2, 4);
        fg_draw_power_tick(&cv, cx, in_vy, 3);
        break;
    }
    case FG_GRID_FOCAL_MASS: {
        /* Golden-ratio primary focal-mass weight zone + counter-balance secondary mass + steelyard balance axis */
        fg_u32 r1 = (min_wh * 22u) / 100u;
        if (r1 < 6u) r1 = 6u;
        fg_u32 r2 = fg_mul_ratio_round(r1, FG_PHI_INV, FG_PHI_SCALE);
        if (r2 < 4u) r2 = 4u;
        /* Steelyard balance axis + subtle rule-of-thirds cross guides */
        fg_draw_seg2(&cv, pvx1, phy2, pvx2, phy1, 1u, 6u);
        fg_draw_seg2(&cv, pvx2, y0, pvx2, y1, 1u, 10u);
        fg_draw_seg2(&cv, x0, phy1, x1, phy1, 1u, 10u);
        /* Secondary counter-balance mass at lower-left Phi & primary focal mass at upper-right Phi */
        fg_draw_ellipse2(&cv, pvx1, phy2, r2, r2, 1u);
        fg_draw_ellipse2(&cv, pvx2, phy1, r1, r1, 2u);
        fg_draw_power_tick(&cv, pvx2, phy1, 4);
        fg_draw_power_tick(&cv, pvx1, phy2, 3);
        fg_draw_power_tick(&cv, cx, cy, 2);
        break;
    }
    case FG_GRID_CROSS: {
        /* Precision full-frame center crosshair + golden-section & quarter tick marks along both axes */
        fg_draw_seg2(&cv, cx, y0, cx, y1, 2u, 0u);
        fg_draw_seg2(&cv, x0, cy, x1, cy, 2u, 0u);
        fg_i32 tk_g = 7;
        fg_i32 tk_q = 4;
        fg_i32 qx1 = x0 + (fg_i32)(W >> 2u), qx3 = x1 - (fg_i32)(W >> 2u);
        fg_i32 qy1 = y0 + (fg_i32)(H >> 2u), qy3 = y1 - (fg_i32)(H >> 2u);
        /* Golden ticks on horizontal & vertical axes */
        fg_draw_seg2(&cv, pvx1, cy - tk_g, pvx1, cy + tk_g, 2u, 0u);
        fg_draw_seg2(&cv, pvx2, cy - tk_g, pvx2, cy + tk_g, 2u, 0u);
        fg_draw_seg2(&cv, cx - tk_g, phy1, cx + tk_g, phy1, 2u, 0u);
        fg_draw_seg2(&cv, cx - tk_g, phy2, cx + tk_g, phy2, 2u, 0u);
        /* Quarter ticks */
        fg_draw_seg2(&cv, qx1, cy - tk_q, qx1, cy + tk_q, 1u, 0u);
        fg_draw_seg2(&cv, qx3, cy - tk_q, qx3, cy + tk_q, 1u, 0u);
        fg_draw_seg2(&cv, cx - tk_q, qy1, cx + tk_q, qy1, 1u, 0u);
        fg_draw_seg2(&cv, cx - tk_q, qy3, cx + tk_q, qy3, 1u, 0u);
        fg_draw_power_tick(&cv, cx, cy, 4);
        break;
    }
    case FG_GRID_VANISHING_PT: {
        /* 1-point perspective: eye-level horizon line + 8 converging rays meeting cleanly at center VP */
        fg_i32 tx1 = x0 + (fg_i32)(W / 4u), tx2 = x1 - (fg_i32)(W / 4u);
        fg_draw_seg2(&cv, cx, y0, cx, y1, 1u, 8u);
        /* 8 converging rays: 4 corners + 4 top/bottom quarter perspective lines */
        fg_draw_seg2(&cv, x0,  y0, cx, cy, 2u, 0u);
        fg_draw_seg2(&cv, x1,  y0, cx, cy, 2u, 0u);
        fg_draw_seg2(&cv, x0,  y1, cx, cy, 2u, 0u);
        fg_draw_seg2(&cv, x1,  y1, cx, cy, 2u, 0u);
        fg_draw_seg2(&cv, tx1, y0, cx, cy, 1u, 0u);
        fg_draw_seg2(&cv, tx2, y0, cx, cy, 1u, 0u);
        fg_draw_seg2(&cv, tx1, y1, cx, cy, 1u, 0u);
        fg_draw_seg2(&cv, tx2, y1, cx, cy, 1u, 0u);
        /* Eye-level horizon line in primary */
        fg_draw_seg2(&cv, x0, cy, x1, cy, 2u, 0u);
        fg_draw_power_tick(&cv, cx, cy, 5);
        break;
    }
    case FG_GRID_FRAMING_DEPTH: {
        /* Nested receding depth rectangles: 85% foreground, 62% midground (Phi), 38% background (1-Phi) + corner connectors */
        fg_rect_t d85, d62, d38;
        fg_inset_percent(r, 85u, &d85);
        fg_inset_percent(r, 62u, &d62);
        fg_inset_percent(r, 38u, &d38);
        fg_i32 a0 = (fg_i32)d85.x, ay0 = (fg_i32)d85.y, a1 = (fg_i32)(d85.x + d85.w - 1u), ay1 = (fg_i32)(d85.y + d85.h - 1u);
        fg_i32 b0 = (fg_i32)d62.x, by0 = (fg_i32)d62.y, b1 = (fg_i32)(d62.x + d62.w - 1u), by1 = (fg_i32)(d62.y + d62.h - 1u);
        fg_i32 c0 = (fg_i32)d38.x, cy0 = (fg_i32)d38.y, c1 = (fg_i32)(d38.x + d38.w - 1u), cy1 = (fg_i32)(d38.y + d38.h - 1u);
        /* Dashed perspective corner connectors (85% -> 38%) */
        fg_draw_seg2(&cv, a0, ay0, c0, cy0, 1u, 6u);
        fg_draw_seg2(&cv, a1, ay0, c1, cy0, 1u, 6u);
        fg_draw_seg2(&cv, a0, ay1, c0, cy1, 1u, 6u);
        fg_draw_seg2(&cv, a1, ay1, c1, cy1, 1u, 6u);
        /* Nested depth frames */
        fg_draw_rect2(&cv, c0, cy0, c1, cy1, 1u, 0u);
        fg_draw_rect2(&cv, b0, by0, b1, by1, 2u, 0u);
        fg_draw_rect2(&cv, a0, ay0, a1, ay1, 2u, 0u);
        fg_draw_power_tick(&cv, cx, cy, 3);
        break;
    }
    case FG_GRID_LEADING_LINES: {
        /* Strong lower-corner, lower-quarter & mid-side converging perspective lines to upper golden horizon focal zone */
        fg_i32 fz_y = phy1; /* Upper golden horizon (0.381966 H) */
        fg_i32 mid_y = y0 + (fg_i32)((H * 68u) / 100u);
        fg_i32 qx1 = x0 + (fg_i32)(W / 4u);
        fg_i32 qx3 = x1 - (fg_i32)(W / 4u);
        /* Upper golden horizon line */
        fg_draw_seg2(&cv, x0, fz_y, x1, fz_y, 1u, 0u);
        /* Mid-side & lower-quarter secondary leading lines */
        fg_draw_seg2(&cv, x0,  mid_y, cx, fz_y, 1u, 0u);
        fg_draw_seg2(&cv, x1,  mid_y, cx, fz_y, 1u, 0u);
        fg_draw_seg2(&cv, qx1, y1,    cx, fz_y, 2u, 0u);
        fg_draw_seg2(&cv, qx3, y1,    cx, fz_y, 2u, 0u);
        /* Primary lower-left & lower-right strong leading lines */
        fg_draw_seg2(&cv, x0,  y1,    cx, fz_y, 2u, 0u);
        fg_draw_seg2(&cv, x1,  y1,    cx, fz_y, 2u, 0u);
        fg_draw_power_tick(&cv, cx, fz_y, 5);
        break;
    }
    default:
        break;
    }
}

/* Draw crisp hairline border (solid when dash_period==0, else dashed) + optional 2px ARRI corner L-brackets. */
static void fg_draw_box(
    void *dst_virt, fg_u32 bmp_w, fg_u32 bmp_h, fg_u32 rowpx, fg_u32 fmt,
    const fg_rect_t *r, fg_u16 col16, fg_u32 col32,
    fg_u16 corner16, fg_u32 corner32, fg_u32 dash_period, fg_u32 corner_len,
    fg_u16 m16, fg_u32 m32)
{
    if (!r || r->w < 4u || r->h < 4u) return;
    fg_u32 x0 = r->x;
    fg_u32 y0 = r->y;
    fg_u32 x1 = (r->x + r->w > 0u) ? (r->x + r->w - 1u) : 0u;
    fg_u32 y1 = (r->y + r->h > 0u) ? (r->y + r->h - 1u) : 0u;
    if (x1 >= bmp_w) x1 = bmp_w - 1u;
    if (y1 >= bmp_h) y1 = bmp_h - 1u;

    if (corner_len > 0u) {
        fg_u32 cl = corner_len;
        if (cl > r->w / 4u) cl = r->w / 4u;
        if (cl > r->h / 4u) cl = r->h / 4u;
        for (fg_u32 k = 0u; k < cl; k++) {
            fg_plot_under_hud(dst_virt, bmp_w, bmp_h, rowpx, fmt, x0 + k, y0,      corner16, corner32, m16, m32);
            fg_plot_under_hud(dst_virt, bmp_w, bmp_h, rowpx, fmt, x0 + k, y0 + 1u, corner16, corner32, m16, m32);
            fg_plot_under_hud(dst_virt, bmp_w, bmp_h, rowpx, fmt, x1 - k, y0,      corner16, corner32, m16, m32);
            fg_plot_under_hud(dst_virt, bmp_w, bmp_h, rowpx, fmt, x1 - k, y0 + 1u, corner16, corner32, m16, m32);
            fg_plot_under_hud(dst_virt, bmp_w, bmp_h, rowpx, fmt, x0 + k, y1,      corner16, corner32, m16, m32);
            fg_plot_under_hud(dst_virt, bmp_w, bmp_h, rowpx, fmt, x0 + k, y1 - 1u, corner16, corner32, m16, m32);
            fg_plot_under_hud(dst_virt, bmp_w, bmp_h, rowpx, fmt, x1 - k, y1,      corner16, corner32, m16, m32);
            fg_plot_under_hud(dst_virt, bmp_w, bmp_h, rowpx, fmt, x1 - k, y1 - 1u, corner16, corner32, m16, m32);
            fg_plot_under_hud(dst_virt, bmp_w, bmp_h, rowpx, fmt, x0,      y0 + k, corner16, corner32, m16, m32);
            fg_plot_under_hud(dst_virt, bmp_w, bmp_h, rowpx, fmt, x0 + 1u, y0 + k, corner16, corner32, m16, m32);
            fg_plot_under_hud(dst_virt, bmp_w, bmp_h, rowpx, fmt, x1,      y0 + k, corner16, corner32, m16, m32);
            fg_plot_under_hud(dst_virt, bmp_w, bmp_h, rowpx, fmt, x1 - 1u, y0 + k, corner16, corner32, m16, m32);
            fg_plot_under_hud(dst_virt, bmp_w, bmp_h, rowpx, fmt, x0,      y1 - k, corner16, corner32, m16, m32);
            fg_plot_under_hud(dst_virt, bmp_w, bmp_h, rowpx, fmt, x0 + 1u, y1 - k, corner16, corner32, m16, m32);
            fg_plot_under_hud(dst_virt, bmp_w, bmp_h, rowpx, fmt, x1,      y1 - k, corner16, corner32, m16, m32);
            fg_plot_under_hud(dst_virt, bmp_w, bmp_h, rowpx, fmt, x1 - 1u, y1 - k, corner16, corner32, m16, m32);
        }
        /* Wave 39: Subtle ARRI/Leica precision corner ticks + edge-midpoint fiducials
         * (strictly inside [x0..x1, y0..y1], 0 px leak into matte, 5x bit-idempotent!) */
        if (cl >= 10u && r->w >= 64u && r->h >= 48u) {
            for (fg_u32 t = 2u; t <= 4u; t++) {
                /* Inner perpendicular corner ticks at bracket endpoints (cl - 1) */
                fg_plot_under_hud(dst_virt, bmp_w, bmp_h, rowpx, fmt, x0 + cl - 1u, y0 + t, corner16, corner32, m16, m32);
                fg_plot_under_hud(dst_virt, bmp_w, bmp_h, rowpx, fmt, x0 + t, y0 + cl - 1u, corner16, corner32, m16, m32);
                fg_plot_under_hud(dst_virt, bmp_w, bmp_h, rowpx, fmt, x1 - (cl - 1u), y0 + t, corner16, corner32, m16, m32);
                fg_plot_under_hud(dst_virt, bmp_w, bmp_h, rowpx, fmt, x1 - t, y0 + cl - 1u, corner16, corner32, m16, m32);
                fg_plot_under_hud(dst_virt, bmp_w, bmp_h, rowpx, fmt, x0 + cl - 1u, y1 - t, corner16, corner32, m16, m32);
                fg_plot_under_hud(dst_virt, bmp_w, bmp_h, rowpx, fmt, x0 + t, y1 - (cl - 1u), corner16, corner32, m16, m32);
                fg_plot_under_hud(dst_virt, bmp_w, bmp_h, rowpx, fmt, x1 - (cl - 1u), y1 - t, corner16, corner32, m16, m32);
                fg_plot_under_hud(dst_virt, bmp_w, bmp_h, rowpx, fmt, x1 - t, y1 - (cl - 1u), corner16, corner32, m16, m32);
            }
            /* Subtle 3 px inward edge-midpoint alignment ticks */
            fg_u32 mx = x0 + (r->w >> 1u);
            fg_u32 my = y0 + (r->h >> 1u);
            for (fg_u32 t = 1u; t <= 3u; t++) {
                fg_plot_under_hud(dst_virt, bmp_w, bmp_h, rowpx, fmt, mx, y0 + t, col16, col32, m16, m32);
                fg_plot_under_hud(dst_virt, bmp_w, bmp_h, rowpx, fmt, mx, y1 - t, col16, col32, m16, m32);
                fg_plot_under_hud(dst_virt, bmp_w, bmp_h, rowpx, fmt, x0 + t, my, col16, col32, m16, m32);
                fg_plot_under_hud(dst_virt, bmp_w, bmp_h, rowpx, fmt, x1 - t, my, col16, col32, m16, m32);
            }
        }
    }

    fg_u32 rec_top_lim = (bmp_h * 48u) / 480u;
    for (fg_u32 x = x0; x <= x1; x++) {
        if (dash_period == 0u || (((x - x0) % dash_period) < (dash_period >> 1u))) {
            /* Dual-social 9:16 dashed top edge yields cleanly across Sony's top REC timer (keeps corners!) */
            int skip_top = (dash_period == 8u && y0 < rec_top_lim && x >= x0 + corner_len && x + corner_len <= x1);
            if (!skip_top) {
                fg_plot_under_hud(dst_virt, bmp_w, bmp_h, rowpx, fmt, x, y0, col16, col32, m16, m32);
            }
            fg_plot_under_hud(dst_virt, bmp_w, bmp_h, rowpx, fmt, x, y1, col16, col32, m16, m32);
        }
    }
    for (fg_u32 y = y0; y <= y1; y++) {
        if (dash_period == 0u || (((y - y0) % dash_period) < (dash_period >> 1u))) {
            fg_plot_under_hud(dst_virt, bmp_w, bmp_h, rowpx, fmt, x0, y, col16, col32, m16, m32);
            fg_plot_under_hud(dst_virt, bmp_w, bmp_h, rowpx, fmt, x1, y, col16, col32, m16, m32);
        }
    }
}

/* =========================================================================
 * Platform Helpers (Labels, Sysmode, Redraw Wakeup)
 * ========================================================================= */

static fg_u32 get_active_matte(volatile struct fg_data *d) {
    if (__atomic_load_n(&d->matte_inited, __ATOMIC_ACQUIRE) == 0u) {
        return FG_DEFAULT_MATTE;
    }
    fg_u32 m = __atomic_load_n(&d->matte_mode, __ATOMIC_ACQUIRE);
    return (m < FG_NMATTE) ? m : FG_DEFAULT_MATTE;
}

/* Zero-throttle DRAW_STATE_B wakeup: lowers cur in [1..3] -> 0u (bypasses appFw 0x0179a3d0 25.33 ms cap!). */
static inline fg_u32 fg_cas_draw_state_b(volatile fg_u32 *dsb) {
    fg_u32 cur = __atomic_load_n(dsb, __ATOMIC_ACQUIRE);
    while (cur >= 1u && cur <= 3u) {
        if (__atomic_compare_exchange_n(dsb, &cur, 0u, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
            return 1u;
        }
    }
    return 0u;
}

#ifndef HOST_TEST
static int prologue_ok(fg_u64 base, fg_u64 off, const fg_u32 *exp, fg_u32 nwords) {
    const volatile fg_u32 *p = (const volatile fg_u32 *)(base + off);
    for (fg_u32 k = 0u; k < nwords; k++) {
        if (p[k] != exp[k]) return 0;
    }
    return 1;
}

static fg_u32 fg_sysmode(void) {
    if (H.base < 0x10000ULL) return 0u;
    fg_u32 *m = APPFW_FN(mode_t_, APPFW_SYSTEM_MODE)();
    return m ? *m : *(const volatile fg_u32 *)(H.base + APPFW_SYSMODE_OFF);
}

static void fg_request_redraw(void) {
    volatile struct fg_data *d = DATA();
    if (H.base < 0x10000ULL) return;
    if (!prologue_ok(H.base, APPFW_DRAW_STATE_B_FN, G_DRAW_STATE_B, 7u)) return;
    fg_u64 got_val = *(const volatile fg_u64 *)(H.base + APPFW_DRAW_STATE_B_GOT);
    fg_u64 dsb_va  = H.base + APPFW_DRAW_STATE_B_OFF;
    if (got_val != dsb_va) return;
    volatile fg_u32 *dsb = (volatile fg_u32 *)dsb_va;
    if (fg_cas_draw_state_b(dsb)) {
        d->wakeup_calls++;
    }
}

__attribute__((noinline)) static fg_u32 label_make(void) {
    static const char s_inst[] = "_ZN2ux6resmgr15ResourceManager15sys_getInstanceEv";
    static const char s_pm[] __attribute__((aligned(8))) = "/proc/self/mem";
    volatile struct fg_data *d = DATA();
    if (H.base < 0x10000ULL) return 2u;

    fg_u64 a = (fg_u64)APPFW_FN(dlsym_t, APPFW_DLSYM)(0, s_inst);
    fg_u64 lb = a - LIBOBJ_INST;
    if (!a || (lb & 0xfffUL)) return 2u;
    if (!prologue_ok(lb, LIBOBJ_INST, G_INST, 7u) ||
        !prologue_ok(lb, LIBOBJ_MKTEXT, G_MKTEXT, 8u)) return 2u;

    fg_u64 impl  = *(const volatile fg_u64 *)(lb + LIBOBJ_IMPL);
    fg_u64 table = impl ? *(const volatile fg_u64 *)(impl + 0x20UL) : 0UL;
    if (!table) return 3u;

    for (fg_u32 k = 0u; k < FG_NLABELS; k++) {
        fg_u32 va = *(const volatile fg_u32 *)(H.base + FG_LABELS[k].va_a);
        fg_u32 vb = *(const volatile fg_u32 *)(H.base + FG_LABELS[k].va_b);
        if (!(va == FG_LABELS[k].exp_a || (va >> 24u) == 1u) ||
            !(vb == FG_LABELS[k].exp_b || (vb >> 24u) == 1u)) return 4u;
    }

    long fd = sc3(56, -100, (long)s_pm, 2); /* O_RDWR */
    if (fd < 0) return 5u;

    fg_u32 code = 1u;
    for (fg_u32 k = 0u; k < FG_NLABELS && code == 1u; k++) {
        int id = ((mktext_t)(lb + LIBOBJ_MKTEXT))((void *)table, FG_LABELS[k].text, (void *)&d->rec[2u * k]);
        if (id == -1 || ((fg_u32)id >> 24u) != 1u) { code = 3u; break; }
        if (k == 0u) d->label_id = (fg_u32)id;
        volatile fg_u32 v = (fg_u32)id;
        if (sc4(68, fd, (long)&v, 4, (long)(H.base + FG_LABELS[k].va_a)) != 4 ||
            sc4(68, fd, (long)&v, 4, (long)(H.base + FG_LABELS[k].va_b)) != 4) {
            code = 5u;
        }
    }
    sc1(57, fd);
    return code;
}
#else
static fg_u32 fg_sysmode(void)       { return host_fg_sysmode(); }
static fg_u32 label_make(void)       { return host_fg_label_make(); }
static void   fg_request_redraw(void){ host_fg_request_redraw(); DATA()->wakeup_calls++; }
#endif

static void ensure_labels(void) {
    volatile struct fg_data *d = DATA();
    if (__atomic_load_n(&d->matte_inited, __ATOMIC_ACQUIRE) == 0u) {
        fg_u32 zero = 0u;
        if (__atomic_compare_exchange_n(&d->matte_inited, &zero, 1u, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
            __atomic_store_n(&d->matte_mode, FG_DEFAULT_MATTE, __ATOMIC_RELEASE);
        }
    }
    if (__atomic_load_n(&d->label, __ATOMIC_ACQUIRE) != 0u) return;
    fg_u32 expected = 0u;
    if (__atomic_compare_exchange_n(&d->label, &expected, 9u, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {
        fg_u32 res = label_make();
        __atomic_store_n(&d->label, res, __ATOMIC_RELEASE);
    }
}

/* =========================================================================
 * Lock-Free OffBitmap Renderer Invoked from xpan_stills_c2_v1::xpan_hook_draw_fb
 * ========================================================================= */

__attribute__((used, noinline))
fg_u32 fg_render_offbitmap(
    void *dst_virt, fg_u32 bmp_w, fg_u32 bmp_h, fg_u32 rowpx, fg_u32 fmt,
    fg_u32 sm, fg_u32 disp_num, fg_u32 disp_den,
    fg_u32 og_mode, fg_u32 dsq_idx, fg_u32 xpan_mode, fg_u32 fc_active)
{
    volatile struct fg_data *d = DATA();
    fg_u32 guide_mode = __atomic_load_n(&d->last, __ATOMIC_ACQUIRE);
    fg_u32 grid_mode  = __atomic_load_n(&d->grid_mode, __ATOMIC_ACQUIRE);
    if (!dst_virt) return 0u;
    if (guide_mode >= FG_NMODES) guide_mode = FG_MODE_OFF;
    if (grid_mode  >= FG_NGRIDS) grid_mode  = FG_GRID_OFF;
    if (guide_mode == FG_MODE_OFF && grid_mode == FG_GRID_OFF) return 0u;
    if (bmp_w < 320u || bmp_w > 1920u || bmp_h < 240u || bmp_h > 1280u ||
        rowpx < bmp_w || (fmt != 1u && fmt != 2u)) {
        return 0u;
    }

    fg_u32 matte_mode = get_active_matte(d);
    fg_layout_t lay;
    fg_compute_layout_ex(bmp_w, bmp_h, sm, disp_num, disp_den,
                         og_mode, dsq_idx, xpan_mode,
                         guide_mode, matte_mode, grid_mode, fc_active, &lay);
    if (!lay.has_primary && !lay.has_grid) return 0u;

    /* 1. HUD-Preserving Matte Shading strictly OUTSIDE primary guide & INSIDE active video viewport */
    fg_u16 m16 = lay.matte_allowed ? fg_matte_px16(matte_mode) : 0u;
    fg_u32 m32 = lay.matte_allowed ? fg_matte_px32(matte_mode) : 0u;
    if (lay.matte_allowed && lay.has_primary) {
        fg_u32 vx0 = lay.vp.x, vy0 = lay.vp.y;
        fg_u32 vx1 = lay.vp.x + lay.vp.w, vy1 = lay.vp.y + lay.vp.h;
        fg_u32 gx0 = lay.primary.x, gy0 = lay.primary.y;
        fg_u32 gx1 = lay.primary.x + lay.primary.w, gy1 = lay.primary.y + lay.primary.h;
        fg_fill_matte_rect(dst_virt, bmp_w, bmp_h, rowpx, fmt, vx0, vy0, vx1, gy0, matte_mode);
        fg_fill_matte_rect(dst_virt, bmp_w, bmp_h, rowpx, fmt, vx0, gy1, vx1, vy1, matte_mode);
        fg_fill_matte_rect(dst_virt, bmp_w, bmp_h, rowpx, fmt, vx0, gy0, gx0, gy1, matte_mode);
        fg_fill_matte_rect(dst_virt, bmp_w, bmp_h, rowpx, fmt, gx1, gy0, vx1, gy1, matte_mode);
    }

    /* 2. Wave 15.1 Golden & Symmetry Composition Grid (conforms to active Frame Guide or full viewport!) */
    if (lay.has_grid) {
        fg_render_composition_grid(dst_virt, bmp_w, bmp_h, rowpx, fmt,
                                   &lay.grid_rect, lay.grid_mode, m16, m32);
    }

    /* 3. Legacy Rule-of-Thirds 3x3 Grid inside Primary Guide (only when Leaf 3 Composition Grid is Off) */
    if (lay.has_thirds && lay.has_primary) {
        const fg_u16 g16 = 0xCCCFu;
        const fg_u32 g32 = 0xFFD0D4DCu;
        fg_u32 gx0 = lay.primary.x, gy0 = lay.primary.y;
        fg_u32 gw  = lay.primary.w, gh  = lay.primary.h;
        fg_u32 vx_a = gx0 + gw / 3u, vx_b = gx0 + (gw * 2u) / 3u;
        fg_u32 hy_a = gy0 + gh / 3u, hy_b = gy0 + (gh * 2u) / 3u;
        for (fg_u32 y = gy0 + 1u; y + 1u < gy0 + gh; y++) {
            if (((y - gy0) & 3u) < 2u) {
                fg_plot_under_hud(dst_virt, bmp_w, bmp_h, rowpx, fmt, vx_a, y, g16, g32, m16, m32);
                fg_plot_under_hud(dst_virt, bmp_w, bmp_h, rowpx, fmt, vx_b, y, g16, g32, m16, m32);
            }
        }
        for (fg_u32 x = gx0 + 1u; x + 1u < gx0 + gw; x++) {
            if (((x - gx0) & 3u) < 2u) {
                fg_plot_under_hud(dst_virt, bmp_w, bmp_h, rowpx, fmt, x, hy_a, g16, g32, m16, m32);
                fg_plot_under_hud(dst_virt, bmp_w, bmp_h, rowpx, fmt, x, hy_b, g16, g32, m16, m32);
            }
        }
    }

    /* 3.5. Wave 31 Subtlety #4: Simultaneous Dual-Delivery Creator Safe Hairlines (27-33% alpha!)
     *      - FG_MODE_16_9_AND_9_16 (Dual 16:9 + 9:16): continuous 33% alpha vertical 9:16 rails +
     *        27% alpha 90% vertical Reels/TikTok safe inner hairlines inside the horizontal frame!
     *      - FG_MODE_240_AND_9_16 (3:2 + 2.39 + 9:16): adds simultaneous 33% alpha 3:2 Open Gate
     *        outer reference hairline when shooting taller Open Gate viewports! */
    if ((guide_mode == FG_MODE_16_9_AND_9_16 || guide_mode == FG_MODE_240_AND_9_16) && lay.has_secondary) {
        /* Wave 39 REC Timer & 3 px Crimson REC Tally Safe-Band Discipline:
         *   - Top Sony REC timer lives in y = [0..47], Top 3 px Tally in y = [48..50] -> clear y < 51 (82 EVF)
         *   - Bot 3 px Tally lives in y = [429..431], Sony bottom bar in y >= 432 -> clear y >= bh - 51
         *   - Guarantees 0 px obstruction of Sony's REC timer AND 0 px holes in the 3 px Crimson REC Tally! */
        fg_u32 sc_t     = (bmp_w >= 960u && bmp_h >= 700u) ? 2u : 1u;
        fg_u32 tally_y0 = (bmp_h * 48u) / 480u;
        fg_u32 tally_y1 = bmp_h - tally_y0;
        fg_u32 safe_y0  = tally_y0 + 3u * sc_t; /* 51 on 480p, 82 on 768p EVF */
        fg_u32 safe_y1  = (tally_y1 > 3u * sc_t) ? (tally_y1 - 3u * sc_t - 1u) : (bmp_h - 1u); /* 428 on 480p */
        fg_u32 rec_x0   = (bmp_w * 28u) / 100u; /* Sony top REC timer horizontal band [179..460] on 640p */
        fg_u32 rec_x1   = (bmp_w * 72u) / 100u;

        fg_u32 sx0 = lay.secondary.x;
        fg_u32 sy0 = lay.secondary.y;
        fg_u32 sx1 = (lay.secondary.x + lay.secondary.w > 0u) ? (lay.secondary.x + lay.secondary.w - 1u) : 0u;
        fg_u32 sy1 = (lay.secondary.y + lay.secondary.h > 0u) ? (lay.secondary.y + lay.secondary.h - 1u) : 0u;
        if (sx1 >= bmp_w) sx1 = bmp_w - 1u;
        if (sy1 >= bmp_h) sy1 = bmp_h - 1u;

        /* Subtle 33.3% alpha continuous vertical 9:16 rails strictly inside [safe_y0..safe_y1] */
        fg_u32 ry0 = (sy0 < safe_y0) ? safe_y0 : sy0;
        fg_u32 ry1 = (sy1 > safe_y1) ? safe_y1 : sy1;
        for (fg_u32 y = ry0; y <= ry1; y++) {
            fg_plot_dual_hairline(dst_virt, bmp_w, bmp_h, rowpx, fmt, sx0, y, FG_DUAL_HAIR16, FG_DUAL_HAIR32, m16, m32);
            fg_plot_dual_hairline(dst_virt, bmp_w, bmp_h, rowpx, fmt, sx1, y, FG_DUAL_HAIR16, FG_DUAL_HAIR32, m16, m32);
        }

        /* Subtle 26.7% alpha 90% vertical Reels/TikTok UI-safe inner hairline guides (REC/Tally-clear!) */
        fg_rect_t vsafe;
        fg_inset_percent(&lay.secondary, 90u, &vsafe);
        if (vsafe.w >= 8u && vsafe.h >= 8u) {
            fg_u32 vx0 = vsafe.x, vy0 = vsafe.y;
            fg_u32 vx1 = vsafe.x + vsafe.w - 1u, vy1 = vsafe.y + vsafe.h - 1u;
            if (vx1 >= bmp_w) vx1 = bmp_w - 1u;
            if (vy1 >= bmp_h) vy1 = bmp_h - 1u;
            fg_u32 svy0 = (vy0 < safe_y0) ? safe_y0 : vy0;
            fg_u32 svy1 = (vy1 > safe_y1) ? safe_y1 : vy1;
            for (fg_u32 y = svy0; y <= svy1; y++) {
                fg_plot_dual_hairline(dst_virt, bmp_w, bmp_h, rowpx, fmt, vx0, y, FG_DUAL_SAFE16, FG_DUAL_SAFE32, m16, m32);
                fg_plot_dual_hairline(dst_virt, bmp_w, bmp_h, rowpx, fmt, vx1, y, FG_DUAL_SAFE16, FG_DUAL_SAFE32, m16, m32);
            }
            for (fg_u32 x = vx0; x <= vx1; x++) {
                if (((x - vx0) & 7u) < 4u) {
                    if (svy0 >= safe_y0 && svy0 <= safe_y1) {
                        fg_plot_dual_hairline(dst_virt, bmp_w, bmp_h, rowpx, fmt, x, svy0, FG_DUAL_SAFE16, FG_DUAL_SAFE32, m16, m32);
                    }
                    if (svy1 >= safe_y0 && svy1 <= safe_y1) {
                        fg_plot_dual_hairline(dst_virt, bmp_w, bmp_h, rowpx, fmt, x, svy1, FG_DUAL_SAFE16, FG_DUAL_SAFE32, m16, m32);
                    }
                }
            }
        }

        /* Triple-Delivery 3:2 OG + 2.39 + 9:16: subtle 33.3% alpha outer Open Gate reference frame:
         *   - Top edge yields across Sony's centered REC timer span [rec_x0..rec_x1]
         *   - Left/right vertical edges yield across the 3 px Crimson REC Tally vertical rails [tally_y0..tally_y1) */
        if (guide_mode == FG_MODE_240_AND_9_16 && lay.has_primary && lay.vp.h > lay.primary.h + 4u) {
            fg_u32 ox0 = lay.vp.x, oy0 = lay.vp.y;
            fg_u32 ox1 = lay.vp.x + lay.vp.w - 1u, oy1 = lay.vp.y + lay.vp.h - 1u;
            if (ox1 >= bmp_w) ox1 = bmp_w - 1u;
            if (oy1 >= bmp_h) oy1 = bmp_h - 1u;
            for (fg_u32 x = ox0; x <= ox1; x++) {
                if (!(oy0 < tally_y0 && x >= rec_x0 && x <= rec_x1)) {
                    fg_plot_dual_hairline(dst_virt, bmp_w, bmp_h, rowpx, fmt, x, oy0, FG_DUAL_HAIR16, FG_DUAL_HAIR32, m16, m32);
                }
                fg_plot_dual_hairline(dst_virt, bmp_w, bmp_h, rowpx, fmt, x, oy1, FG_DUAL_HAIR16, FG_DUAL_HAIR32, m16, m32);
            }
            for (fg_u32 y = oy0; y <= oy1; y++) {
                if (y >= tally_y0 && y < tally_y1 && (ox0 < 3u * sc_t || ox1 >= bmp_w - 3u * sc_t)) {
                    continue; /* Never block 3 px Crimson REC Tally vertical rails! */
                }
                fg_plot_dual_hairline(dst_virt, bmp_w, bmp_h, rowpx, fmt, ox0, y, FG_DUAL_HAIR16, FG_DUAL_HAIR32, m16, m32);
                fg_plot_dual_hairline(dst_virt, bmp_w, bmp_h, rowpx, fmt, ox1, y, FG_DUAL_HAIR16, FG_DUAL_HAIR32, m16, m32);
            }
        }
    }

    /* 4. Primary Guide Box (solid crisp white hairline + 12px 2px-thick ARRI corner L-brackets) */
    if (lay.has_primary) {
        fg_draw_box(dst_virt, bmp_w, bmp_h, rowpx, fmt, &lay.primary,
                    0xEEEFu, 0xFFE8ECF0u, 0xFFFFu, 0xFFFFFFFFu, 0u, 12u, m16, m32);
    }

    /* 5. Secondary Guide Box (Dual Social Cyan dashed 4on/4off + 8px corners, OR Title/90% Safe Amber dashed) */
    if (lay.has_secondary) {
        if (lay.secondary_is_title_safe) {
            fg_draw_box(dst_virt, bmp_w, bmp_h, rowpx, fmt, &lay.secondary,
                        0xFA2Fu, 0xFF28B0FFu, 0xFC4Fu, 0xFF48CCFFu, 6u, 6u, m16, m32);
        } else {
            fg_draw_box(dst_virt, bmp_w, bmp_h, rowpx, fmt, &lay.secondary,
                        0x3BFFu, 0xFFF8BD38u, 0x7EFFu, 0xFFFFE078u, 8u, 8u, m16, m32);
        }
    }

    /* 6. Wave 39: Precision 4 px Center-Cross Hairline (k=2..5 = exact 4 px arms, 3 px center aperture)
     *    - Single-aspect cinema guides: crisp 4 px white center cross with subtle 1 px contrast shadow
     *    - Dual-delivery guides: crisp center pip + calm 4 px translucent center cross hairline */
    if (lay.has_primary) {
        fg_u32 cx = lay.primary.x + (lay.primary.w >> 1u);
        fg_u32 cy = lay.primary.y + (lay.primary.h >> 1u);
        if (lay.has_center_cross) {
            for (fg_u32 k = 2u; k <= 5u; k++) {
                if (cx >= k) {
                    fg_plot_dual_hairline(dst_virt, bmp_w, bmp_h, rowpx, fmt, cx - k + 1u, cy + 1u, FG_GRID_SHD16, FG_GRID_SHD32, m16, m32);
                    fg_plot_under_hud(dst_virt, bmp_w, bmp_h, rowpx, fmt, cx - k, cy, 0xFFFFu, 0xFFFFFFFFu, m16, m32);
                }
                fg_plot_dual_hairline(dst_virt, bmp_w, bmp_h, rowpx, fmt, cx + k + 1u, cy + 1u, FG_GRID_SHD16, FG_GRID_SHD32, m16, m32);
                fg_plot_under_hud(dst_virt, bmp_w, bmp_h, rowpx, fmt, cx + k, cy, 0xFFFFu, 0xFFFFFFFFu, m16, m32);
                if (cy >= k) {
                    fg_plot_dual_hairline(dst_virt, bmp_w, bmp_h, rowpx, fmt, cx + 1u, cy - k + 1u, FG_GRID_SHD16, FG_GRID_SHD32, m16, m32);
                    fg_plot_under_hud(dst_virt, bmp_w, bmp_h, rowpx, fmt, cx, cy - k, 0xFFFFu, 0xFFFFFFFFu, m16, m32);
                }
                fg_plot_dual_hairline(dst_virt, bmp_w, bmp_h, rowpx, fmt, cx + 1u, cy + k + 1u, FG_GRID_SHD16, FG_GRID_SHD32, m16, m32);
                fg_plot_under_hud(dst_virt, bmp_w, bmp_h, rowpx, fmt, cx, cy + k, 0xFFFFu, 0xFFFFFFFFu, m16, m32);
            }
        } else if (lay.has_center_dot) {
            fg_plot_under_hud(dst_virt, bmp_w, bmp_h, rowpx, fmt, cx, cy, 0xFFFFu, 0xFFFFFFFFu, m16, m32);
            for (fg_u32 k = 2u; k <= 5u; k++) {
                if (cx >= k) fg_plot_dual_hairline(dst_virt, bmp_w, bmp_h, rowpx, fmt, cx - k, cy, FG_DUAL_SAFE16, FG_DUAL_SAFE32, m16, m32);
                fg_plot_dual_hairline(dst_virt, bmp_w, bmp_h, rowpx, fmt, cx + k, cy, FG_DUAL_SAFE16, FG_DUAL_SAFE32, m16, m32);
                if (cy >= k) fg_plot_dual_hairline(dst_virt, bmp_w, bmp_h, rowpx, fmt, cx, cy - k, FG_DUAL_SAFE16, FG_DUAL_SAFE32, m16, m32);
                fg_plot_dual_hairline(dst_virt, bmp_w, bmp_h, rowpx, fmt, cx, cy + k, FG_DUAL_SAFE16, FG_DUAL_SAFE32, m16, m32);
            }
        }
    }

    const fg_rect_t *rep_pg = lay.has_primary ? &lay.primary : &lay.grid_rect;
    d->last_vp_xy = (lay.vp.x << 16u) | (lay.vp.y & 0xFFFFu);
    d->last_vp_wh = (lay.vp.w << 16u) | (lay.vp.h & 0xFFFFu);
    d->last_pg_xy = (rep_pg->x << 16u) | (rep_pg->y & 0xFFFFu);
    d->last_pg_wh = (rep_pg->w << 16u) | (rep_pg->h & 0xFFFFu);
    d->render_calls++;
    return 1u;
}

/* =========================================================================
 * Native Sony Menu Entrypoints: Leaf 1 (0x05a59068), Leaf 2 (0x05a53430), Leaf 3 (0x05a86b50)
 * ========================================================================= */

/* Pinned at offset 0x40 (.text.1avail) for lock-free discovery from xpan_stills_c2_v1! */
#if !defined(HOST_TEST) && !defined(__APPLE__)
__attribute__((section(".text.1avail"), used))
#else
__attribute__((used))
#endif
fg_u32 fg_avail(void) {
    ensure_labels();
    fg_u32 sm = fg_sysmode();
    return (sm == 2u || sm == 3u) ? 0u : 1u;
}

__attribute__((used))
fg_u32 fg_cond(void) {
    ensure_labels();
    return 1u;
}

/* Leaf 1 (+0x78): Guide Preset getter (0..11) — lock-free, 0 syscalls! */
__attribute__((used))
fg_u32 fg_get(void) {
    volatile struct fg_data *d = DATA();
    __atomic_fetch_add(&d->gets, 1u, __ATOMIC_RELAXED);
    fg_u32 st = __atomic_load_n(&d->staged, __ATOMIC_ACQUIRE);
    if (st) return st - 1u;
    fg_u32 m = __atomic_load_n(&d->last, __ATOMIC_ACQUIRE);
    return (m < FG_NMODES) ? m : 0u;
}

/* Leaf 1 (+0x80): Stage browsed Guide Preset (0..11) */
__attribute__((used))
void fg_set(fg_u32 raw) {
    ensure_labels();
    if (raw < FG_NMODES) {
        __atomic_store_n(&DATA()->staged, raw + 1u, __ATOMIC_RELEASE);
    }
}

/* Leaf 1 (+0x88): ENTER-to-commit Guide Preset (maps native aliases 3209..3220 -> 0..11) */
__attribute__((used))
fg_u32 fg_commit(fg_u32 alias) {
    volatile struct fg_data *d = DATA();
    ensure_labels();
    __atomic_store_n(&d->staged, 0u, __ATOMIC_RELEASE);
    fg_u32 target = 99u;
    for (fg_u32 k = 0u; k < FG_NMODES; k++) {
        if (FG_GUIDE_ALIASES[k] == alias) { target = k; break; }
    }
    if (target >= FG_NMODES) return 0u;
    fg_u32 prev = __atomic_exchange_n(&d->last, target, __ATOMIC_ACQ_REL);
    d->commits++;
    if (prev != target) {
        d->last_change_kind = 1u;
        __atomic_fetch_add(&d->change_seq, 1u, __ATOMIC_ACQ_REL);
        fg_request_redraw();
    }
    return 1u;
}

/* Leaf 2 (+0x78): Matte Opacity getter (0..5, default 2 = 50% Matte) — lock-free, 0 syscalls! */
__attribute__((used))
fg_u32 fg_matte_get(void) {
    volatile struct fg_data *d = DATA();
    fg_u32 st = __atomic_load_n(&d->matte_staged, __ATOMIC_ACQUIRE);
    if (st) return st - 1u;
    return get_active_matte(d);
}

/* Leaf 2 (+0x80): Matte Opacity stage (0..5) */
__attribute__((used))
void fg_matte_set(fg_u32 raw) {
    ensure_labels();
    if (raw < FG_NMATTE) {
        __atomic_store_n(&DATA()->matte_staged, raw + 1u, __ATOMIC_RELEASE);
    }
}

/* Leaf 2 (+0x88): Matte Opacity commit (aliases 3234..3239 -> 0..5) */
__attribute__((used))
fg_u32 fg_matte_commit(fg_u32 alias) {
    volatile struct fg_data *d = DATA();
    ensure_labels();
    __atomic_store_n(&d->matte_staged, 0u, __ATOMIC_RELEASE);
    fg_u32 target = 99u;
    for (fg_u32 k = 0u; k < FG_NMATTE; k++) {
        if (FG_MATTE_ALIASES[k] == alias) { target = k; break; }
    }
    if (target >= FG_NMATTE) return 0u;
    fg_u32 prev = get_active_matte(d);
    __atomic_store_n(&d->matte_inited, 1u, __ATOMIC_RELEASE);
    __atomic_store_n(&d->matte_mode, target, __ATOMIC_RELEASE);
    d->matte_commits++;
    if (prev != target) {
        d->last_change_kind = 2u;
        __atomic_fetch_add(&d->change_seq, 1u, __ATOMIC_ACQ_REL);
        fg_request_redraw();
    }
    return 1u;
}

/* Leaf 3 (+0x78): Composition Grid getter (0..22) — lock-free, 0 syscalls! */
__attribute__((used))
fg_u32 fg_grid_get(void) {
    volatile struct fg_data *d = DATA();
    __atomic_fetch_add(&d->grid_gets, 1u, __ATOMIC_RELAXED);
    fg_u32 st = __atomic_load_n(&d->grid_staged, __ATOMIC_ACQUIRE);
    if (st) return st - 1u;
    fg_u32 m = __atomic_load_n(&d->grid_mode, __ATOMIC_ACQUIRE);
    return (m < FG_NGRIDS) ? m : 0u;
}

/* Leaf 3 (+0x80): Composition Grid stage (0..22) */
__attribute__((used))
void fg_grid_set(fg_u32 raw) {
    ensure_labels();
    if (raw < FG_NGRIDS) {
        __atomic_store_n(&DATA()->grid_staged, raw + 1u, __ATOMIC_RELEASE);
    }
}

/* Leaf 3 (+0x88): Composition Grid commit (aliases 1188..1210 -> 0..22) */
__attribute__((used))
fg_u32 fg_grid_commit(fg_u32 alias) {
    volatile struct fg_data *d = DATA();
    ensure_labels();
    __atomic_store_n(&d->grid_staged, 0u, __ATOMIC_RELEASE);
    fg_u32 target = 99u;
    for (fg_u32 k = 0u; k < FG_NGRIDS; k++) {
        if (FG_GRID_ALIASES[k] == alias) { target = k; break; }
    }
    if (target >= FG_NGRIDS) return 0u;
    fg_u32 prev = __atomic_exchange_n(&d->grid_mode, target, __ATOMIC_ACQ_REL);
    d->grid_commits++;
    if (prev != target) {
        d->last_change_kind = 3u;
        __atomic_fetch_add(&d->change_seq, 1u, __ATOMIC_ACQ_REL);
        fg_request_redraw();
    }
    return 1u;
}
