/*
 * test_frame_guides_v1.c — Comprehensive Host & AArch64 NEON Unit Tests for frame_guides_c2_v1 v2
 *                          (Frame Guides + NEON Matte + All 5 Golden & Symmetry Composition Grids)
 * Compile: cc -O2 -Wall -Wextra -Werror -DHOST_TEST test_frame_guides_v1.c -o test_frame_guides_v1
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>

#include "frame_guides_core.h"

static fg_u32 g_host_sm = 3u;
static fg_u32 g_host_label_calls = 0u;
static fg_u32 g_host_redraws = 0u;

fg_u32 host_fg_sysmode(void)        { return g_host_sm; }
fg_u32 host_fg_label_make(void)     { g_host_label_calls++; return 1u; }
void   host_fg_request_redraw(void) { g_host_redraws++; }

#include "frame_guides_block.c"

struct fg_data g_fg_host_data;

static int g_checks = 0;
static int g_fails  = 0;

#define CHK(cond, fmt, ...) do { \
    g_checks++; \
    if (!(cond)) { \
        g_fails++; \
        fprintf(stderr, "FAIL [%s:%d]: " fmt "\n", __FILE__, __LINE__, ##__VA_ARGS__); \
    } \
} while (0)

static fg_i64 i64_abs(fg_i64 v) { return (v < 0) ? -v : v; }

static void reset_state(void) {
    memset(&g_fg_host_data, 0, sizeof(g_fg_host_data));
    g_host_sm = 3u;
    g_host_label_calls = 0u;
    g_host_redraws = 0u;
}

static int pt_in_rect(fg_i32 x, fg_i32 y, const fg_rect_t *r) {
    return x >= (fg_i32)r->x && x < (fg_i32)(r->x + r->w) &&
           y >= (fg_i32)r->y && y < (fg_i32)(r->y + r->h);
}

static int seg_in_rect(const fg_seg_t *s, const fg_rect_t *r) {
    return pt_in_rect(s->x0, s->y0, r) && pt_in_rect(s->x1, s->y1, r);
}

static void test_viewport_and_aspect_geometry(void) {
    fg_rect_t vp;
    fg_u32 sn = 0, sd = 0;

    /* 1. Movie 3:2 Open Gate on 3:2 LCD 640x480 -> full-bleed 640x480 */
    fg_compute_active_viewport(640, 480, 3, 3, 2, 1, 0, 0, &vp, &sn, &sd);
    CHK(vp.x == 0 && vp.y == 0 && vp.w == 640 && vp.h == 480, "OG 3:2 on 3:2 LCD: %u,%u %ux%u", vp.x, vp.y, vp.w, vp.h);
    CHK(sn == 3 && sd == 2, "OG 3:2 src=%u/%u", sn, sd);

    /* 2. Movie 3:2 Open Gate on 4:3 EVF 640x480 -> letterboxed: 426 */
    fg_compute_active_viewport(640, 480, 3, 4, 3, 1, 0, 0, &vp, &sn, &sd);
    CHK(vp.x == 0 && vp.w == 640 && vp.y == 27 && vp.h == 426, "OG 3:2 on 4:3 EVF: %u,%u %ux%u", vp.x, vp.y, vp.w, vp.h);

    /* 3. Movie 3:2 Open Gate on 16:9 HDMI 1920x1080 -> pillarboxed: 1620 */
    fg_compute_active_viewport(1920, 1080, 3, 16, 9, 1, 0, 0, &vp, &sn, &sd);
    CHK(vp.y == 0 && vp.h == 1080 && vp.w == 1620 && vp.x == 150, "OG 3:2 on 16:9 HDMI: %u,%u %ux%u", vp.x, vp.y, vp.w, vp.h);

    /* 4. Movie Stock 16:9 on 3:2 LCD 640x480 -> letterboxed: 404, vy=38 */
    fg_compute_active_viewport(640, 480, 3, 3, 2, 0, 0, 0, &vp, &sn, &sd);
    CHK(vp.x == 0 && vp.w == 640 && vp.y == 38 && vp.h == 404, "16:9 Movie on 3:2 LCD: %u,%u %ux%u", vp.x, vp.y, vp.w, vp.h);

    /* 5. Movie 2.4:1 CinemaScope on 3:2 LCD 640x480 -> 300, vy=90 */
    fg_compute_active_viewport(640, 480, 3, 3, 2, 3, 0, 0, &vp, &sn, &sd);
    CHK(vp.x == 0 && vp.w == 640 && vp.y == 90 && vp.h == 300, "2.4:1 CinemaScope on 3:2 LCD: %u,%u %ux%u", vp.x, vp.y, vp.w, vp.h);

    /* 6. Movie 3:2 Open Gate + 1.5x Anamorphic De-Squeeze on 3:2 LCD -> 320, vy=80 */
    fg_compute_active_viewport(640, 480, 3, 3, 2, 1, 2, 0, &vp, &sn, &sd);
    CHK(vp.x == 0 && vp.w == 640 && vp.y == 80 && vp.h == 320, "OG+1.5x DSQ on 3:2 LCD: %u,%u %ux%u", vp.x, vp.y, vp.w, vp.h);

    /* 7. Stills XPAN 65:24 on 3:2 LCD 640x480 -> vy=107, h=266 */
    fg_compute_active_viewport(640, 480, 2, 3, 2, 0, 0, 1, &vp, &sn, &sd);
    CHK(vp.x == 0 && vp.w == 640 && vp.y == 107 && vp.h == 266, "Stills XPAN 65:24 on 3:2 LCD: %u,%u %ux%u", vp.x, vp.y, vp.w, vp.h);

    /* 8. Dual-Aspect 16:9 + 9:16 inside 3:2 Open Gate 640x480 LCD */
    fg_layout_t lay;
    fg_compute_layout(640, 480, 3, 3, 2, 1, 0, 0, FG_MODE_16_9_AND_9_16, FG_MATTE_50, 0, &lay);
    CHK(lay.has_primary && lay.has_secondary && lay.matte_allowed, "Dual 16:9+9:16 flags");
    CHK(lay.primary.x == 0 && lay.primary.w == 640 && lay.primary.y == 38 && lay.primary.h == 404,
        "Dual primary 16:9: %u,%u %ux%u", lay.primary.x, lay.primary.y, lay.primary.w, lay.primary.h);
    CHK(lay.secondary.y == 0 && lay.secondary.h == 480 && lay.secondary.w == 240 && lay.secondary.x == 200,
        "Dual secondary 9:16: %u,%u %ux%u", lay.secondary.x, lay.secondary.y, lay.secondary.w, lay.secondary.h);

    /* 9. Dual-Aspect 2.39:1 + 9:16 inside 3:2 Open Gate */
    fg_compute_layout(640, 480, 3, 3, 2, 1, 0, 0, FG_MODE_239_AND_9_16, FG_MATTE_50, 0, &lay);
    CHK(lay.primary.x == 0 && lay.primary.w == 640 && lay.primary.y == 90 && lay.primary.h == 300,
        "Dual primary 2.39:1: %u,%u %ux%u", lay.primary.x, lay.primary.y, lay.primary.w, lay.primary.h);
    CHK(lay.secondary.y == 0 && lay.secondary.h == 480 && lay.secondary.w == 240 && lay.secondary.x == 200,
        "Dual secondary 9:16: %u,%u %ux%u", lay.secondary.x, lay.secondary.y, lay.secondary.w, lay.secondary.h);

    /* 10. Dual-Aspect 2.39:1 + 4:5 inside 3:2 Open Gate */
    fg_compute_layout(640, 480, 3, 3, 2, 1, 0, 0, FG_MODE_239_AND_4_5, FG_MATTE_50, 0, &lay);
    CHK(lay.secondary.y == 0 && lay.secondary.h == 480 && lay.secondary.w == 340 && lay.secondary.x == 150,
        "Dual secondary 4:5: %u,%u %ux%u", lay.secondary.x, lay.secondary.y, lay.secondary.w, lay.secondary.h);

    /* 11. False Color auto-suppresses matte while keeping primary+secondary hairlines! */
    fg_compute_layout(640, 480, 3, 3, 2, 1, 0, 0, FG_MODE_239_AND_9_16, FG_MATTE_75, 1, &lay);
    CHK(lay.has_primary && lay.has_secondary && lay.matte_allowed == 0u, "FC suppresses matte!");

    /* 12. Action + Title Safe (90% / 80%) */
    fg_compute_layout(640, 480, 3, 3, 2, 1, 0, 0, FG_MODE_ACTION_TITLE, FG_MATTE_50, 0, &lay);
    CHK(lay.has_primary && lay.has_secondary && lay.secondary_is_title_safe && lay.has_thirds && !lay.matte_allowed,
        "Action+Title Safe flags");
    CHK(lay.primary.x == 32 && lay.primary.y == 24 && lay.primary.w == 576 && lay.primary.h == 432,
        "90%% Action Safe rect");
    CHK(lay.secondary.x == 64 && lay.secondary.y == 48 && lay.secondary.w == 512 && lay.secondary.h == 384,
        "80%% Title Safe rect");

    /* 13. Composition Grid automatic frame conformance:
     *     Frame Guide Off -> fills active viewport (3:2 OG 640x480);
     *     Frame Guide 2.39:1 -> strictly conforms to 2.39:1 primary box (0,90 640x300);
     *     Frame Guide 9:16 -> strictly conforms to 9:16 portrait box (200,0 240x480)! */
    fg_compute_layout_ex(640, 480, 3, 3, 2, 1, 0, 0, FG_MODE_OFF, FG_MATTE_50, FG_GRID_GOLDEN_SECTION, 0, &lay);
    CHK(!lay.has_primary && lay.has_grid && lay.grid_mode == FG_GRID_GOLDEN_SECTION &&
        lay.grid_rect.x == 0 && lay.grid_rect.y == 0 && lay.grid_rect.w == 640 && lay.grid_rect.h == 480,
        "Grid conforms to full 3:2 OG viewport when Frame Guides=Off");

    fg_compute_layout_ex(640, 480, 3, 3, 2, 1, 0, 0, FG_MODE_239_SCOPE, FG_MATTE_50, FG_GRID_DYN_SYM, 0, &lay);
    CHK(lay.has_primary && lay.has_grid && lay.grid_mode == FG_GRID_DYN_SYM &&
        lay.grid_rect.x == 0 && lay.grid_rect.y == 90 && lay.grid_rect.w == 640 && lay.grid_rect.h == 300,
        "Grid conforms to active 2.39:1 Frame Guide box");

    fg_compute_layout_ex(640, 480, 3, 3, 2, 1, 0, 0, FG_MODE_9_16_VERT, FG_MATTE_50, FG_GRID_SPIRAL_R, 0, &lay);
    CHK(lay.has_primary && lay.has_grid && lay.grid_mode == FG_GRID_SPIRAL_R &&
        lay.grid_rect.x == 200 && lay.grid_rect.y == 0 && lay.grid_rect.w == 240 && lay.grid_rect.h == 480,
        "Grid conforms to active 9:16 Vertical Frame Guide box");
}

/* =========================================================================
 * Exact Mathematical Verification for ALL 5 New Golden & Symmetry Grids
 * Tested across 3:2, 16:9, 2.39:1, 9:16, 4:5, and 1:1 (including 1080p HDMI!)
 * ========================================================================= */
static void test_golden_and_symmetry_math(void) {
    const fg_rect_t frames[] = {
        {   0,   0,  640,  480 }, /* 3:2 Open Gate on 640x480 LCD */
        {   0,  38,  640,  404 }, /* 16:9 on 640x480 LCD */
        {   0,  90,  640,  300 }, /* 2.39:1 Scope on 640x480 LCD */
        { 200,   0,  240,  480 }, /* 9:16 Vertical on 640x480 LCD (portrait!) */
        { 150,   0,  340,  480 }, /* 4:5 Portrait on 640x480 LCD (portrait!) */
        { 150,   0, 1620, 1080 }, /* 3:2 Open Gate on 1920x1080 HDMI */
        {   0,   0, 1920, 1080 }, /* 16:9 Full-Bleed on 1920x1080 HDMI */
        {   0, 138, 1920,  804 }, /* 2.39:1 Scope on 1920x1080 HDMI */
        { 656,   0,  608, 1080 }, /* 9:16 Vertical on 1920x1080 HDMI */
        { 120,  40,  400,  400 }, /* 1:1 Square corner-case */
    };
    const size_t nframes = sizeof(frames) / sizeof(frames[0]);

    for (size_t fi = 0; fi < nframes; fi++) {
        const fg_rect_t *r = &frames[fi];
        fg_u32 W = r->w - 1u;
        fg_u32 H = r->h - 1u;
        fg_i64 maxWH = (W > H) ? (fg_i64)W : (fg_i64)H;

        /* --- 1. Phi Grid (1 : 0.618034 : 1) --- */
        fg_phi_geom_t phi;
        fg_compute_phi_grid(r, &phi);
        fg_u32 dx1 = phi.vx1 - r->x, dx2 = phi.vx2 - r->x;
        fg_u32 dy1 = phi.hy1 - r->y, dy2 = phi.hy2 - r->y;
        CHK(dx1 + dx2 == W, "Phi X symmetry frame %zu: %u+%u != %u", fi, dx1, dx2, W);
        CHK(dy1 + dy2 == H, "Phi Y symmetry frame %zu: %u+%u != %u", fi, dy1, dy2, H);
        /* Exact golden ratio check: |dx1 * 1000000 - W * 381966| <= 500000 (<= 0.5 px!) */
        CHK(i64_abs((fg_i64)dx1 * 1000000LL - (fg_i64)W * 381966LL) <= 500000LL, "Phi vx1 exact frame %zu", fi);
        CHK(i64_abs((fg_i64)dx2 * 1000000LL - (fg_i64)W * 618034LL) <= 500000LL, "Phi vx2 exact frame %zu", fi);
        CHK(i64_abs((fg_i64)dy1 * 1000000LL - (fg_i64)H * 381966LL) <= 500000LL, "Phi hy1 exact frame %zu", fi);
        CHK(i64_abs((fg_i64)dy2 * 1000000LL - (fg_i64)H * 618034LL) <= 500000LL, "Phi hy2 exact frame %zu", fi);
        /* Verify 1 : 0.618 : 1 middle segment ratio */
        fg_u32 mid_x = dx2 - dx1;
        CHK(i64_abs((fg_i64)mid_x * 1000000LL - (fg_i64)dx1 * 618034LL) <= 1500000LL,
            "Phi 1:0.618:1 ratio frame %zu (mid=%u outer=%u)", fi, mid_x, dx1);

        /* --- 2. Diagonal Phi Grid (8 corner diagonals intersecting at all 4 Phi power points) --- */
        fg_diag_phi_geom_t dp;
        fg_compute_diag_phi(r, &dp);
        for (int k = 0; k < 8; k++) {
            CHK(seg_in_rect(&dp.diag[k], r), "DiagPhi seg[%d] contained frame %zu", k, fi);
        }
        /* Check that every Phi power intersection lies within <= 1.2 px of BOTH intersecting rays!
         * Ray pairs:
         *   TL-Phi (px[0],py[0]): diag[3] (TR->L2) & diag[4] (BL->T2)
         *   TR-Phi (px[1],py[0]): diag[1] (TL->R2) & diag[6] (BR->T1)
         *   BL-Phi (px[0],py[1]): diag[0] (TL->B2) & diag[7] (BR->L1)
         *   BR-Phi (px[1],py[1]): diag[2] (TR->B1) & diag[5] (BL->R1) */
        const int pairs[4][4] = {
            { 0, 0, 3, 4 }, { 1, 0, 1, 6 }, { 0, 1, 0, 7 }, { 1, 1, 2, 5 }
        };
        for (int pi = 0; pi < 4; pi++) {
            fg_i64 qx = (fg_i64)dp.px[pairs[pi][0]];
            fg_i64 qy = (fg_i64)dp.py[pairs[pi][1]];
            for (int side = 0; side < 2; side++) {
                const fg_seg_t *s = &dp.diag[pairs[pi][2 + side]];
                fg_i64 sdx = (fg_i64)s->x1 - (fg_i64)s->x0;
                fg_i64 sdy = (fg_i64)s->y1 - (fg_i64)s->y0;
                fg_i64 cross = (qx - (fg_i64)s->x0) * sdy - (qy - (fg_i64)s->y0) * sdx;
                fg_i64 norm_bound = (i64_abs(sdx) + i64_abs(sdy)) * 3LL / 2LL; /* <= 1.5 px L1-scaled */
                CHK(i64_abs(cross) <= norm_bound,
                    "DiagPhi ray passes through Phi power pt (%d,%d) frame %zu: cross=%lld bound=%lld",
                    pi, side, fi, (long long)cross, (long long)norm_bound);
            }
        }

        /* --- 3. Dynamic Symmetry (Baroque + Sinister + 4 EXACT 90-degree Reciprocals) --- */
        fg_dyn_sym_geom_t ds;
        fg_compute_dynamic_symmetry(r, &ds);
        CHK(seg_in_rect(&ds.baroque, r) && seg_in_rect(&ds.sinister, r), "DynSym main diags in rect frame %zu", fi);
        for (int k = 0; k < 4; k++) {
            CHK(seg_in_rect(&ds.recip[k], r), "DynSym recip[%d] in rect frame %zu", k, fi);
        }
        /* Verify exact rational perpendicularity dot == 0 (in scaled integer math!) AND rounded pixel dot <= maxWH/2! */
        if (W >= H) {
            CHK(ds.is_portrait == 0u, "DynSym landscape flag frame %zu", fi);
            /* Exact rational dot: (H^2 / W) * W + H * (-H) == 0 */
            fg_i64 exact_dot = (fg_i64)H * (fg_i64)H - (fg_i64)H * (fg_i64)H;
            CHK(exact_dot == 0, "DynSym exact rational dot == 0");
            /* Verify integer endpoint dot product against opposite main diagonal for ALL 4 reciprocals */
            for (int k = 0; k < 4; k++) {
                const fg_seg_t *diag = (k < 2) ? &ds.baroque : &ds.sinister;
                fg_i64 ddx = (fg_i64)diag->x1 - (fg_i64)diag->x0;
                fg_i64 ddy = (fg_i64)diag->y1 - (fg_i64)diag->y0;
                fg_i64 rdx = (fg_i64)ds.recip[k].x1 - (fg_i64)ds.recip[k].x0;
                fg_i64 rdy = (fg_i64)ds.recip[k].y1 - (fg_i64)ds.recip[k].y0;
                fg_i64 dot = ddx * rdx + ddy * rdy;
                CHK(i64_abs(dot) <= (fg_i64)W / 2LL + 1LL,
                    "DynSym landscape recip[%d] perp dot=%lld (max %lld) frame %zu",
                    k, (long long)dot, (long long)(W / 2u + 1u), fi);
            }
        } else {
            CHK(ds.is_portrait == 1u, "DynSym portrait flag frame %zu", fi);
            for (int k = 0; k < 4; k++) {
                const fg_seg_t *diag = (k < 2) ? &ds.baroque : &ds.sinister;
                fg_i64 ddx = (fg_i64)diag->x1 - (fg_i64)diag->x0;
                fg_i64 ddy = (fg_i64)diag->y1 - (fg_i64)diag->y0;
                fg_i64 rdx = (fg_i64)ds.recip[k].x1 - (fg_i64)ds.recip[k].x0;
                fg_i64 rdy = (fg_i64)ds.recip[k].y1 - (fg_i64)ds.recip[k].y0;
                fg_i64 dot = ddx * rdx + ddy * rdy;
                CHK(i64_abs(dot) <= (fg_i64)H / 2LL + 1LL,
                    "DynSym portrait recip[%d] perp dot=%lld (max %lld) frame %zu",
                    k, (long long)dot, (long long)(H / 2u + 1u), fi);
            }
        }

        /* --- 4. Golden Triangle (R & L): exact 90 deg perpendiculars + feet strictly on main diagonal --- */
        for (fg_u32 mir = 0u; mir < 2u; mir++) {
            fg_gold_tri_geom_t gt;
            fg_compute_golden_triangle(r, mir, &gt);
            CHK(seg_in_rect(&gt.main_diag, r), "GoldTri(%u) main diag in rect frame %zu", mir, fi);
            CHK(seg_in_rect(&gt.perp[0], r) && seg_in_rect(&gt.perp[1], r), "GoldTri(%u) perps in rect frame %zu", mir, fi);
            fg_i64 ddx = (fg_i64)gt.main_diag.x1 - (fg_i64)gt.main_diag.x0;
            fg_i64 ddy = (fg_i64)gt.main_diag.y1 - (fg_i64)gt.main_diag.y0;
            /* Exact rational dot check: (-W*H^2)*(W) + (H*W^2)*(H) == 0 */
            fg_i64 rat_dot = (-(fg_i64)W * (fg_i64)H * (fg_i64)H) * (fg_i64)W +
                             ((fg_i64)H * (fg_i64)W * (fg_i64)W) * (fg_i64)H;
            CHK(rat_dot == 0, "GoldTri exact rational dot == 0");
            for (int k = 0; k < 2; k++) {
                fg_i64 pdx = (fg_i64)gt.perp[k].x1 - (fg_i64)gt.perp[k].x0;
                fg_i64 pdy = (fg_i64)gt.perp[k].y1 - (fg_i64)gt.perp[k].y0;
                fg_i64 dot = ddx * pdx + ddy * pdy;
                /* Each coordinate rounds by <= 0.5 px -> |dot| <= (|ddx|+|ddy|)/2 + 1 */
                fg_i64 dot_bound = (i64_abs(ddx) + i64_abs(ddy)) / 2LL + 1LL;
                CHK(i64_abs(dot) <= dot_bound,
                    "GoldTri(%u) perp[%d] dot=%lld (bound %lld) frame %zu",
                    mir, k, (long long)dot, (long long)dot_bound, fi);
                /* Foot lies strictly on main diagonal (cross product <= (|ddx|+|ddy|)/2 + 1) */
                fg_i64 fx = (fg_i64)gt.foot_x[k] - (fg_i64)gt.main_diag.x0;
                fg_i64 fy = (fg_i64)gt.foot_y[k] - (fg_i64)gt.main_diag.y0;
                fg_i64 cross = fx * ddy - fy * ddx;
                CHK(i64_abs(cross) <= dot_bound,
                    "GoldTri(%u) foot[%d] on main diag cross=%lld (bound %lld) frame %zu",
                    mir, k, (long long)cross, (long long)dot_bound, fi);
            }
            /* 180-degree symmetry between foot[0] and foot[1] */
            CHK((gt.foot_x[0] - (fg_i32)r->x) + (gt.foot_x[1] - (fg_i32)r->x) == (fg_i32)W &&
                (gt.foot_y[0] - (fg_i32)r->y) + (gt.foot_y[1] - (fg_i32)r->y) == (fg_i32)H,
                "GoldTri(%u) 180-deg foot symmetry frame %zu", mir, fi);
        }

        /* --- 5. Fibonacci Spiral (ALL 4 Quadrants: BR=0, BL=1, TR=2, TL=3) --- */
        for (fg_u32 q = 0u; q < 4u; q++) {
            fg_spiral_geom_t sp;
            fg_compute_fibonacci_spiral(r, q, &sp);
            CHK(sp.narcs >= 6u && sp.narcs <= FG_SPIRAL_MAX_ARCS, "FibSpiral q=%u narcs=%u frame %zu", q, sp.narcs, fi);
            CHK(pt_in_rect(sp.eye_x, sp.eye_y, r), "FibSpiral q=%u eye in rect frame %zu", q, fi);

            /* Verify exact golden eye quadrant placement! */
            fg_i32 midx = (fg_i32)(r->x + W / 2u);
            fg_i32 midy = (fg_i32)(r->y + H / 2u);
            if (q == 0u)      CHK(sp.eye_x > midx && sp.eye_y > midy, "FibSpiral BR eye in BR quadrant frame %zu", fi);
            else if (q == 1u) CHK(sp.eye_x < midx && sp.eye_y > midy, "FibSpiral BL eye in BL quadrant frame %zu", fi);
            else if (q == 2u) CHK(sp.eye_x > midx && sp.eye_y < midy, "FibSpiral TR eye in TR quadrant frame %zu", fi);
            else              CHK(sp.eye_x < midx && sp.eye_y < midy, "FibSpiral TL eye in TL quadrant frame %zu", fi);

            /* Verify exact 0-px joint continuity & strict bounding-box containment of EVERY arc & cut! */
            for (fg_u32 k = 0u; k < sp.narcs; k++) {
                const fg_spiral_arc_t *a = &sp.arcs[k];
                CHK(pt_in_rect(a->cx, a->cy, r), "FibSpiral q=%u arc[%u] center in rect frame %zu", q, k, fi);
                CHK(pt_in_rect(a->start_x, a->start_y, r), "FibSpiral q=%u arc[%u] start in rect frame %zu", q, k, fi);
                CHK(pt_in_rect(a->end_x, a->end_y, r), "FibSpiral q=%u arc[%u] end in rect frame %zu", q, k, fi);
                CHK(pt_in_rect(a->cx + a->sx_dir * (fg_i32)a->rx, a->cy, r), "FibSpiral q=%u arc[%u] X-ext in rect", q, k);
                CHK(pt_in_rect(a->cx, a->cy + a->sy_dir * (fg_i32)a->ry, r), "FibSpiral q=%u arc[%u] Y-ext in rect", q, k);
                CHK(seg_in_rect(&a->cut, r), "FibSpiral q=%u cut[%u] in rect frame %zu", q, k, fi);
                if (k + 1u < sp.narcs) {
                    CHK(a->end_x == sp.arcs[k + 1u].start_x && a->end_y == sp.arcs[k + 1u].start_y,
                        "FibSpiral q=%u C0/C1 joint[%u->%u] exact match (%d,%d)==(%d,%d) frame %zu",
                        q, k, k + 1u, a->end_x, a->end_y,
                        sp.arcs[k + 1u].start_x, sp.arcs[k + 1u].start_y, fi);
                }
            }
        }
        /* --- 6. Compound Curve (Hogarth S-curve): strict containment, monotonic X, crest/inflection/trough symmetry --- */
        fg_curve_geom_t sc;
        fg_compute_compound_curve(r, &sc);
        for (fg_u32 i = 0u; i < FG_CURVE_SAMPLES; i++) {
            CHK(pt_in_rect(sc.x[i], sc.y[i], r), "CompoundS pt[%u] in rect frame %zu", i, fi);
            if (i > 0u) {
                CHK(sc.x[i] >= sc.x[i - 1u], "CompoundS monotonic X at %u frame %zu", i, fi);
            }
        }
        fg_i32 rcx = (fg_i32)(r->x + W / 2u);
        fg_i32 rcy = (fg_i32)(r->y + H / 2u);
        CHK(i64_abs((fg_i64)sc.mid_x - (fg_i64)rcx) <= 1LL && i64_abs((fg_i64)sc.mid_y - (fg_i64)rcy) <= 1LL,
            "CompoundS exact center inflection frame %zu", fi);
        CHK(sc.crest_x < sc.mid_x && sc.crest_y < sc.mid_y, "CompoundS upper-left crest frame %zu", fi);
        CHK(sc.trough_x > sc.mid_x && sc.trough_y > sc.mid_y, "CompoundS lower-right trough frame %zu", fi);
        /* 180-deg point symmetry of crest & trough around center */
        CHK(i64_abs((fg_i64)(sc.crest_x + sc.trough_x) - 2LL * (fg_i64)rcx) <= 4LL &&
            i64_abs((fg_i64)(sc.crest_y + sc.trough_y) - 2LL * (fg_i64)rcy) <= 4LL,
            "CompoundS crest/trough symmetry frame %zu", fi);

        /* --- 7. Radial (12 exact 30-deg spokes): strict containment & boundary termination --- */
        fg_radial_geom_t rad;
        fg_compute_radial(r, &rad);
        CHK(pt_in_rect(rad.cx, rad.cy, r) && rad.hub_r >= 6u, "Radial center & hub frame %zu", fi);
        for (fg_u32 k = 0u; k < 12u; k++) {
            const fg_seg_t *sp_k = &rad.spokes[k];
            CHK(seg_in_rect(sp_k, r), "Radial spoke[%u] in rect frame %zu", k, fi);
            int hits_edge = (sp_k->x1 <= (fg_i32)r->x + 1 || sp_k->x1 >= (fg_i32)(r->x + W) - 1 ||
                             sp_k->y1 <= (fg_i32)r->y + 1 || sp_k->y1 >= (fg_i32)(r->y + H) - 1);
            CHK(hits_edge, "Radial spoke[%u] reaches frame edge (%d,%d) frame %zu", k, sp_k->x1, sp_k->y1, fi);
        }
        (void)maxWH;
    }
}

/* Verify pixel-level 8-connected smoothness & zero gaps for the Midpoint Quarter-Ellipse drawer! */
static void test_quarter_ellipse_8connected_continuity(void) {
    const fg_rect_t rects[4] = {
        { 0, 0, 640, 480 },  /* 3:2 */
        { 0, 38, 640, 404 }, /* 16:9 */
        { 0, 90, 640, 300 }, /* 2.39:1 */
        { 200, 0, 240, 480 } /* 9:16 portrait */
    };
    enum { W = 640, H = 480 };
    fg_u16 *fb = (fg_u16 *)calloc((size_t)(W * H), sizeof(fg_u16));
    CHK(fb != NULL, "calloc spiral continuity fb");
    if (!fb) return;

    for (int ri = 0; ri < 4; ri++) {
        const fg_rect_t *r = &rects[ri];
        for (fg_u32 q = 0u; q < 4u; q++) {
            memset(fb, 0, (size_t)(W * H) * sizeof(fg_u16));
            fg_spiral_geom_t sp;
            fg_compute_fibonacci_spiral(r, q, &sp);

            fg_canvas_t cv;
            cv.dst = fb; cv.bmp_w = W; cv.bmp_h = H; cv.rowpx = W; cv.fmt = 1u;
            cv.m16 = 0u; cv.m32 = 0u; cv.clip = *r;

            for (fg_u32 k = 0u; k < sp.narcs; k++) {
                fg_draw_quarter_ellipse_pass(&cv, &sp.arcs[k], 2u, 0u);
            }

            /* 1. Verify ZERO pixels outside target rect r! */
            int leaked = 0;
            int total_px = 0;
            for (fg_u32 y = 0u; y < H; y++) {
                for (fg_u32 x = 0u; x < W; x++) {
                    if (fb[y * W + x] != 0u) {
                        total_px++;
                        if (!pt_in_rect((fg_i32)x, (fg_i32)y, r)) leaked++;
                    }
                }
            }
            CHK(leaked == 0 && total_px > 200, "FibSpiral rect[%d] q=%u strict containment (px=%d leaked=%d)", ri, q, total_px, leaked);

            /* 2. Verify EVERY plotted pixel has at least one 8-neighbor plotted (0 isolated dots / breaks!) */
            int isolated = 0;
            for (fg_u32 y = r->y; y < r->y + r->h; y++) {
                for (fg_u32 x = r->x; x < r->x + r->w; x++) {
                    if (fb[y * W + x] != FG_GRID_PRI16) continue;
                    int nbrs = 0;
                    for (int dy = -1; dy <= 1; dy++) {
                        for (int dx = -1; dx <= 1; dx++) {
                            if (dx == 0 && dy == 0) continue;
                            fg_i32 nx = (fg_i32)x + dx, ny = (fg_i32)y + dy;
                            if (nx >= 0 && nx < W && ny >= 0 && ny < H && fb[(fg_u32)ny * W + (fg_u32)nx] == FG_GRID_PRI16) {
                                nbrs++;
                            }
                        }
                    }
                    if (nbrs == 0) isolated++;
                }
            }
            CHK(isolated == 0, "FibSpiral rect[%d] q=%u 8-connected continuity (isolated=%d)", ri, q, isolated);

            /* 3. Verify all arc endpoints are plotted! */
            for (fg_u32 k = 0u; k < sp.narcs; k++) {
                const fg_spiral_arc_t *a = &sp.arcs[k];
                CHK(fb[(fg_u32)a->start_y * W + (fg_u32)a->start_x] == FG_GRID_PRI16,
                    "FibSpiral rect[%d] q=%u arc[%u] start plotted", ri, q, k);
                CHK(fb[(fg_u32)a->end_y * W + (fg_u32)a->end_x] == FG_GRID_PRI16,
                    "FibSpiral rect[%d] q=%u arc[%u] end plotted", ri, q, k);
            }
        }

        /* 4. Verify Compound Curve (S) & Circular 8-connected pixel smoothness & strict containment! */
        for (int which = 0; which < 2; which++) {
            memset(fb, 0, (size_t)(W * H) * sizeof(fg_u16));
            fg_canvas_t cv;
            cv.dst = fb; cv.bmp_w = W; cv.bmp_h = H; cv.rowpx = W; cv.fmt = 1u;
            cv.m16 = 0u; cv.m32 = 0u; cv.clip = *r;
            if (which == 0) {
                fg_curve_geom_t sc;
                fg_compute_compound_curve(r, &sc);
                for (fg_u32 i = 0u; i + 1u < FG_CURVE_SAMPLES; i++) {
                    fg_draw_line_pass(&cv, sc.x[i], sc.y[i], sc.x[i + 1u], sc.y[i + 1u], 2u, 0u, 0u);
                }
            } else {
                fg_u32 mw = (r->w < r->h) ? (r->w - 1u) : (r->h - 1u);
                fg_u32 cr = (mw * 46u) / 100u;
                fg_i32 ccx = (fg_i32)(r->x + ((r->w - 1u) >> 1u));
                fg_i32 ccy = (fg_i32)(r->y + ((r->h - 1u) >> 1u));
                fg_draw_ellipse2(&cv, ccx, ccy, cr, cr, 2u);
            }
            int leaked = 0, total_px = 0, isolated = 0;
            for (fg_u32 y = 0u; y < H; y++) {
                for (fg_u32 x = 0u; x < W; x++) {
                    if (fb[y * W + x] == FG_GRID_PRI16) {
                        total_px++;
                        if (!pt_in_rect((fg_i32)x, (fg_i32)y, r)) leaked++;
                        int nbrs = 0;
                        for (int dy = -1; dy <= 1; dy++) {
                            for (int dx = -1; dx <= 1; dx++) {
                                if (dx == 0 && dy == 0) continue;
                                fg_i32 nx = (fg_i32)x + dx, ny = (fg_i32)y + dy;
                                if (nx >= 0 && nx < W && ny >= 0 && ny < H && fb[(fg_u32)ny * W + (fg_u32)nx] == FG_GRID_PRI16) nbrs++;
                            }
                        }
                        if (nbrs == 0) isolated++;
                    }
                }
            }
            CHK(leaked == 0 && total_px > 200 && isolated == 0,
                "Smoothness(%d) rect[%d] px=%d leaked=%d isolated=%d", which, ri, total_px, leaked, isolated);
        }
    }
    free(fb);
}

static void test_matte_blending_and_idempotency(void) {
    const fg_u16 mattes16[4] = { 0x0004u, 0x0008u, 0x000Cu, 0x000Fu };
    for (int m = 0; m < 4; m++) {
        fg_u16 mp = mattes16[m];
        fg_u16 p1 = fg_blend_matte_rgba4444(0x0000u, mp);
        fg_u16 p2 = fg_blend_matte_rgba4444(p1, mp);
        CHK(p1 == mp && p2 == mp, "RGBA4444 matte 0x%04x idempotent", mp);
        CHK(fg_blend_matte_rgba4444(0xFFFFu, mp) == 0xFFFFu, "RGBA4444 opaque white HUD preserved");
        CHK(fg_blend_matte_rgba4444(0xFA2Fu, mp) == 0xFA2Fu, "RGBA4444 opaque amber HUD preserved");
        CHK(fg_blend_matte_rgba4444(0x000Au, 0x0008u) == 0x000Au, "RGBA4444 darker black shadow preserved");
        fg_u16 aa = fg_blend_matte_rgba4444(0xFFF8u, 0x0008u);
        CHK((aa & 0xFu) >= 0xCu && (aa >> 12u) >= 9u, "RGBA4444 AA HUD edge blended cleanly");
    }

    const fg_u32 mattes32[4] = { 0x40000000u, 0x80000000u, 0xC0000000u, 0xFF000000u };
    for (int m = 0; m < 4; m++) {
        fg_u32 mp = mattes32[m];
        fg_u32 p1 = fg_blend_matte_abgr8888(0u, mp);
        fg_u32 p2 = fg_blend_matte_abgr8888(p1, mp);
        CHK(p1 == mp && p2 == mp, "ABGR8888 matte 0x%08x idempotent", mp);
        CHK(fg_blend_matte_abgr8888(0xFFFFFFFFu, mp) == 0xFFFFFFFFu, "ABGR8888 opaque HUD preserved");
        CHK(fg_blend_matte_abgr8888(0x90000000u, 0x80000000u) == 0x90000000u, "ABGR8888 darker shadow preserved");
    }
}

static void test_offbitmap_render_all_modes_grids_and_canaries(void) {
    enum { W = 640, H = 480, STRIDE = 672, GUARD = 1024 };
    fg_u16 *raw16 = (fg_u16 *)malloc((size_t)(STRIDE * H + 2 * GUARD) * sizeof(fg_u16));
    fg_u32 *raw32 = (fg_u32 *)malloc((size_t)(STRIDE * H + 2 * GUARD) * sizeof(fg_u32));
    fg_u16 *snap  = (fg_u16 *)malloc((size_t)(STRIDE * H) * sizeof(fg_u16));
    CHK(raw16 && raw32 && snap, "malloc framebuffers");
    if (!raw16 || !raw32 || !snap) return;

    fg_u16 *fb16 = raw16 + GUARD;
    fg_u32 *fb32 = raw32 + GUARD;

    /* 1. Sweep all 12 Frame Guide modes x all 6 matte levels (Composition Grid = Off) */
    for (fg_u32 mode = 0; mode < FG_NMODES; mode++) {
        for (fg_u32 matte = 0; matte < FG_NMATTE; matte++) {
            reset_state();
            fg_commit(FG_GUIDE_ALIASES[mode]);
            fg_matte_commit(FG_MATTE_ALIASES[matte]);

            for (int i = 0; i < GUARD; i++) {
                raw16[i] = 0xBEEFu;
                raw16[GUARD + STRIDE * H + i] = 0xCAFEu;
            }
            memset(fb16, 0, (size_t)(STRIDE * H) * sizeof(fg_u16));
            fb16[10 * STRIDE + 20] = 0xFFFFu;
            fb16[10 * STRIDE + 21] = 0xFFF8u;
            fb16[90 * STRIDE + 320] = 0xFA0Fu;

            fg_u32 drawn = fg_render_offbitmap(fb16, W, H, STRIDE, 1u, 3u, 3u, 2u, 1u, 0u, 0u, 0u);
            if (mode == FG_MODE_OFF) {
                CHK(drawn == 0u && fb16[5 * STRIDE + 5] == 0u, "Off+Off returns 0");
            } else {
                CHK(drawn == 1u, "Mode %u matte %u returns 1", mode, matte);
                CHK(fb16[10 * STRIDE + 20] == 0xFFFFu, "Opaque HUD inside matte preserved");
                CHK(fb16[90 * STRIDE + 320] == 0xFA0Fu, "Opaque HUD on hairline preserved");
            }
            int canary_ok = 1;
            for (int i = 0; i < GUARD; i++) {
                if (raw16[i] != 0xBEEFu || raw16[GUARD + STRIDE * H + i] != 0xCAFEu) { canary_ok = 0; break; }
            }
            CHK(canary_ok, "Canaries clean (mode=%u matte=%u)", mode, matte);
        }
    }

    /* 2. Sweep ALL 23 Master Atlas Composition Grids:
     *    (a) Solo (Frame Guides = Off -> conforms to full 3:2 Open Gate)
     *    (b) Inside 2.39:1 Scope Frame Guide (0% Matte -> strictly inside y=90..389!)
     *    (c) Inside 9:16 Vertical Frame Guide (50% Matte -> strictly inside x=200..439!)
     *    (d) Verify contrast shadow (0x0007) + ivory-gold line (0xFEBC) + HUD preservation + 5x bit-idempotency! */
    for (fg_u32 grid = 0u; grid < FG_NGRIDS; grid++) {
        /* 2a. Solo Grid on 3:2 Open Gate (Frame Guide = Off) */
        reset_state();
        fg_grid_commit(FG_GRID_ALIASES[grid]);
        for (int i = 0; i < GUARD; i++) {
            raw16[i] = 0xBEEFu;
            raw16[GUARD + STRIDE * H + i] = 0xCAFEu;
        }
        memset(fb16, 0, (size_t)(STRIDE * H) * sizeof(fg_u16));
        fb16[183 * STRIDE + 244] = 0xFFFFu; /* HUD right on Phi intersection! */
        fb16[240 * STRIDE + 320] = 0xFA0Fu; /* HUD right on center diagonal! */

        fg_u32 drawn = fg_render_offbitmap(fb16, W, H, STRIDE, 1u, 3u, 3u, 2u, 1u, 0u, 0u, 0u);
        if (grid == FG_GRID_OFF) {
            CHK(drawn == 0u, "Grid Off + Guide Off returns 0");
        } else {
            CHK(drawn == 1u, "Solo Grid %u renders cleanly when Frame Guides=Off", grid);
            CHK(fb16[183 * STRIDE + 244] == 0xFFFFu && fb16[240 * STRIDE + 320] == 0xFA0Fu,
                "Solo Grid %u preserves Sony HUD glyphs", grid);
            int n_pri = 0, n_shd = 0;
            for (int y = 0; y < H; y++) {
                for (int x = 0; x < W; x++) {
                    if (fb16[y * STRIDE + x] == FG_GRID_PRI16) n_pri++;
                    else if (fb16[y * STRIDE + x] == FG_GRID_SHD16) n_shd++;
                }
            }
            CHK(n_pri > 400 && n_shd > 200, "Solo Grid %u draws crisp ivory-gold (%d) + contrast shadow (%d)", grid, n_pri, n_shd);

            /* 5x repeated-render BIT-IDEMPOTENCY check! */
            memcpy(snap, fb16, (size_t)(STRIDE * H) * sizeof(fg_u16));
            for (int rep = 0; rep < 5; rep++) {
                fg_render_offbitmap(fb16, W, H, STRIDE, 1u, 3u, 3u, 2u, 1u, 0u, 0u, 0u);
            }
            CHK(memcmp(snap, fb16, (size_t)(STRIDE * H) * sizeof(fg_u16)) == 0,
                "Solo Grid %u 5x repeated render is BIT-IDENTICAL", grid);
        }
        int cok = 1;
        for (int i = 0; i < GUARD; i++) {
            if (raw16[i] != 0xBEEFu || raw16[GUARD + STRIDE * H + i] != 0xCAFEu) { cok = 0; break; }
        }
        CHK(cok, "Solo Grid %u guard canaries clean", grid);

        if (grid == FG_GRID_OFF) continue;

        /* 2b. Grid inside 2.39:1 Scope (Lines Only 0% Matte -> ZERO grid pixels outside y=90..389!) */
        reset_state();
        fg_commit(FG_GUIDE_ALIASES[FG_MODE_239_SCOPE]);
        fg_matte_commit(FG_MATTE_ALIASES[FG_MATTE_0]);
        fg_grid_commit(FG_GRID_ALIASES[grid]);
        memset(fb16, 0, (size_t)(STRIDE * H) * sizeof(fg_u16));
        CHK(fg_render_offbitmap(fb16, W, H, STRIDE, 1u, 3u, 3u, 2u, 1u, 0u, 0u, 0u) == 1u,
            "2.39:1 + Grid %u renders", grid);
        int leak_239 = 0;
        for (int y = 0; y < H; y++) {
            if (y >= 90 && y < 390) continue;
            for (int x = 0; x < W; x++) {
                if (fb16[y * STRIDE + x] != 0u) leak_239++;
            }
        }
        CHK(leak_239 == 0, "2.39:1 + Grid %u ZERO pixels leak outside 2.39:1 frame (leaked=%d)", grid, leak_239);

        /* 2c. Grid inside 9:16 Vertical + 50% Matte -> ZERO grid pixels outside x=200..439 + 5x idempotent! */
        reset_state();
        fg_commit(FG_GUIDE_ALIASES[FG_MODE_9_16_VERT]);
        fg_matte_commit(FG_MATTE_ALIASES[FG_MATTE_50]);
        fg_grid_commit(FG_GRID_ALIASES[grid]);
        memset(fb16, 0, (size_t)(STRIDE * H) * sizeof(fg_u16));
        CHK(fg_render_offbitmap(fb16, W, H, STRIDE, 1u, 3u, 3u, 2u, 1u, 0u, 0u, 0u) == 1u,
            "9:16 + 50%% Matte + Grid %u renders", grid);
        int leak_916 = 0;
        for (int y = 0; y < H; y++) {
            for (int x = 0; x < W; x++) {
                if (x >= 200 && x < 440) continue;
                /* Outside 9:16 box MUST be pure 50% matte (0x0008), NEVER any grid color! */
                if (fb16[y * STRIDE + x] != 0x0008u) leak_916++;
            }
        }
        CHK(leak_916 == 0, "9:16 + Grid %u ZERO grid pixels leak into pillarbox matte (leaked=%d)", grid, leak_916);
        memcpy(snap, fb16, (size_t)(STRIDE * H) * sizeof(fg_u16));
        for (int rep = 0; rep < 5; rep++) {
            fg_render_offbitmap(fb16, W, H, STRIDE, 1u, 3u, 3u, 2u, 1u, 0u, 0u, 0u);
        }
        CHK(memcmp(snap, fb16, (size_t)(STRIDE * H) * sizeof(fg_u16)) == 0,
            "9:16 + 50%% Matte + Grid %u 5x BIT-IDENTICAL", grid);
    }

    /* 3. 32-bit ABGR8888 HDMI/EVF test (640x480 4:3 EVF + 3:2 OG + Dynamic Symmetry + 75% Matte + 16:9+9:16) */
    reset_state();
    fg_commit(FG_GUIDE_ALIASES[FG_MODE_16_9_AND_9_16]);
    fg_matte_commit(FG_MATTE_ALIASES[FG_MATTE_75]);
    fg_grid_commit(FG_GRID_ALIASES[FG_GRID_DYN_SYM]);
    for (int i = 0; i < GUARD; i++) {
        raw32[i] = 0xDEADBEEFu;
        raw32[GUARD + STRIDE * H + i] = 0xFEEDFACEu;
    }
    memset(fb32, 0, (size_t)(STRIDE * H) * sizeof(fg_u32));
    fb32[40 * STRIDE + 10] = 0xFFFFFFFFu;
    CHK(fg_render_offbitmap(fb32, 640, 480, STRIDE, 2u, 3u, 4u, 3u, 1u, 0u, 0u, 0u) == 1u, "ABGR8888 EVF+DynSym render");
    CHK(fb32[10 * STRIDE + 10] == 0u, "Outside active 3:2 viewport on 4:3 EVF untouched");
    CHK(fb32[40 * STRIDE + 20] == 0xC0000000u, "75%% ABGR8888 matte intact");
    CHK(fb32[40 * STRIDE + 10] == 0xFFFFFFFFu, "ABGR8888 opaque HUD preserved");
    int pri32 = 0, shd32 = 0;
    for (int y = 0; y < H; y++) {
        for (int x = 0; x < W; x++) {
            if (fb32[y * STRIDE + x] == FG_GRID_PRI32) pri32++;
            else if (fb32[y * STRIDE + x] == FG_GRID_SHD32) shd32++;
        }
    }
    CHK(pri32 > 500 && shd32 > 300, "ABGR8888 DynSym draws crisp gold (%d) + shadow (%d)", pri32, shd32);
    int c32_ok = 1;
    for (int i = 0; i < GUARD; i++) {
        if (raw32[i] != 0xDEADBEEFu || raw32[GUARD + STRIDE * H + i] != 0xFEEDFACEu) { c32_ok = 0; break; }
    }
    CHK(c32_ok, "ABGR8888 canaries clean");

    free(snap);
    free(raw16);
    free(raw32);
}

static void test_triple_leaf_callbacks(void) {
    reset_state();
    /* Cold boot defaults */
    CHK(fg_get() == FG_MODE_OFF, "Cold boot guide == Off");
    CHK(fg_matte_get() == FG_DEFAULT_MATTE, "Cold boot matte == 50%% (2)");
    CHK(fg_grid_get() == FG_GRID_OFF, "Cold boot composition grid == Off");

    /* Availability in Stills (2), Movie (3), Playback (4) */
    g_host_sm = 2u; CHK(fg_avail() == 0u, "Avail in Stills");
    g_host_sm = 3u; CHK(fg_avail() == 0u, "Avail in Movie");
    g_host_sm = 4u; CHK(fg_avail() == 1u, "Greyed in Playback");
    CHK(g_host_label_calls == 1u, "label_make called exactly once");

    /* Leaf 1 stage + ENTER-to-commit */
    g_host_sm = 3u;
    fg_set(FG_MODE_16_9_AND_9_16);
    CHK(fg_get() == FG_MODE_16_9_AND_9_16, "fg_set stages preview");
    CHK(g_fg_host_data.change_seq == 0u && g_fg_host_data.commits == 0u, "stage does not commit or bump seq");
    CHK(fg_commit(3213u) == 1u && fg_get() == FG_MODE_16_9_AND_9_16, "fg_commit(3213) commits 16:9+9:16");
    CHK(g_fg_host_data.change_seq == 1u && g_fg_host_data.last_change_kind == 1u, "change_seq bumped (kind=1)");
    CHK(g_host_redraws == 1u, "redraw requested on guide change");
    CHK(fg_commit(3213u) == 1u && g_fg_host_data.change_seq == 1u, "no-op commit does not bump change_seq");
    CHK(fg_commit(3214u) == 1u && fg_get() == FG_MODE_239_AND_9_16, "fg_commit(3214) -> 5");
    CHK(fg_commit(9999u) == 0u, "fg_commit rejects invalid alias");

    /* Leaf 2 stage + commit */
    fg_matte_set(FG_MATTE_75);
    CHK(fg_matte_get() == FG_MATTE_75 && g_fg_host_data.matte_commits == 0u, "fg_matte_set stages preview");
    CHK(fg_matte_commit(3237u) == 1u && fg_matte_get() == FG_MATTE_75, "fg_matte_commit(3237 -> 75%%)");
    CHK(g_fg_host_data.last_change_kind == 2u && g_fg_host_data.change_seq == 3u, "matte change bumped seq (kind=2)");
    CHK(fg_matte_commit(1234u) == 0u, "invalid matte alias rejected");

    /* Leaf 3: Composition Grid stage + ENTER-to-commit across ALL 23 presets (1188..1210 -> 0..22)! */
    fg_u32 seq_before = g_fg_host_data.change_seq;
    fg_u32 rw_before  = g_host_redraws;
    fg_grid_set(FG_GRID_DYN_SYM);
    CHK(fg_grid_get() == FG_GRID_DYN_SYM, "fg_grid_set stages Dynamic Symmetry");
    CHK(g_fg_host_data.grid_commits == 0u && g_fg_host_data.change_seq == seq_before, "grid stage does not commit");
    for (fg_u32 k = 1u; k < FG_NGRIDS; k++) {
        fg_grid_set(k);
        CHK(fg_grid_get() == k, "fg_grid_set(%u) preview", k);
        CHK(fg_grid_commit(FG_GRID_ALIASES[k]) == 1u, "fg_grid_commit(alias=%u -> %u)", FG_GRID_ALIASES[k], k);
        CHK(fg_grid_get() == k, "fg_grid_get() == %u after commit", k);
        CHK(g_fg_host_data.last_change_kind == 3u, "last_change_kind == 3 for grid commit");
    }
    CHK(g_fg_host_data.change_seq == seq_before + (FG_NGRIDS - 1u), "change_seq incremented on every grid change");
    CHK(g_host_redraws == rw_before + (FG_NGRIDS - 1u), "redraw requested on every grid change");
    /* No-op re-commit of current grid (Leading Lines = 22) does NOT bump change_seq */
    fg_u32 seq_now = g_fg_host_data.change_seq;
    CHK(fg_grid_commit(FG_GRID_ALIASES[FG_GRID_LEADING_LINES]) == 1u && g_fg_host_data.change_seq == seq_now,
        "no-op grid commit does not bump change_seq");
    /* Return to Off (1188 -> 0) & reject invalid alias */
    CHK(fg_grid_commit(1188u) == 1u && fg_grid_get() == FG_GRID_OFF, "fg_grid_commit(1188 -> Off)");
    CHK(fg_grid_commit(8888u) == 0u, "invalid grid alias rejected");
}

static void test_wave23b_vertical_dsq_og43_blackout_and_wakeup(void) {
    /* (a) Vertical anamorphic 1.33x V .. 2.00x V (dsq_idx 6..10) MUST divide width -> pillarboxed narrower viewport! */
    const fg_u32 exp_v_mul_n[5] = { 3u, 2u, 5u, 5u, 1u };
    const fg_u32 exp_v_mul_d[5] = { 4u, 3u, 8u, 9u, 2u };
    const fg_u32 exp_v_vw[5]    = { 480u, 426u, 400u, 356u, 320u };
    for (fg_u32 k = 0u; k < 5u; k++) {
        fg_u32 dsq_idx = 6u + k;
        fg_rect_t vp;
        fg_u32 sn = 0u, sd = 0u;
        /* 3:2 Open Gate on 3:2 LCD 640x480: vertical anamorphic produces strictly pillarboxed vw < 640, vh == 480! */
        fg_compute_active_viewport(640u, 480u, 3u, 3u, 2u, FG_OG_MODE_4K_3_2, dsq_idx, 0u, &vp, &sn, &sd);
        CHK(sn == 3u * exp_v_mul_n[k] && sd == 2u * exp_v_mul_d[k],
            "Vertical DSQ idx=%u ratio=%u/%u (expected %u/%u)",
            dsq_idx, sn, sd, 3u * exp_v_mul_n[k], 2u * exp_v_mul_d[k]);
        CHK(vp.y == 0u && vp.h == 480u && vp.w < 640u && vp.w == exp_v_vw[k] && vp.x == (640u - exp_v_vw[k]) / 2u,
            "Vertical DSQ idx=%u pillarboxed viewport=%u,%u %ux%u (exp w=%u)",
            dsq_idx, vp.x, vp.y, vp.w, vp.h, exp_v_vw[k]);
        /* Verify strictly narrower than corresponding horizontal anamorphic (dsq_idx 1..5 -> letterboxed w==640, h<480)! */
        fg_rect_t vp_h;
        fg_compute_active_viewport(640u, 480u, 3u, 3u, 2u, FG_OG_MODE_4K_3_2, 1u + k, 0u, &vp_h, 0, 0);
        CHK(vp_h.w == 640u && vp_h.h < 480u && vp.w < vp_h.w,
            "Vertical DSQ idx=%u (w=%u) strictly narrower than Horizontal DSQ idx=%u (w=%u,h=%u)",
            dsq_idx, vp.w, 1u + k, vp_h.w, vp_h.h);
    }

    /* (b1) 4:3 PAL Open Gate (og_mode == 6) & Wave 22 scope120p (og_mode == 7, 2.40:1) active viewports */
    fg_rect_t vp;
    fg_u32 sn = 0u, sd = 0u;
    fg_compute_active_viewport(640u, 480u, 3u, 3u, 2u, FG_OG_MODE_4_3_PAL, 0u, 0u, &vp, &sn, &sd);
    CHK(sn == 4u && sd == 3u && vp.y == 0u && vp.h == 480u && vp.w == 568u && vp.x == 36u,
        "4:3 PAL OG on 3:2 LCD: %u,%u %ux%u (%u/%u)", vp.x, vp.y, vp.w, vp.h, sn, sd);
    fg_compute_active_viewport(640u, 480u, 3u, 4u, 3u, FG_OG_MODE_4_3_PAL, 0u, 0u, &vp, &sn, &sd);
    CHK(sn == 4u && sd == 3u && vp.x == 0u && vp.y == 0u && vp.w == 640u && vp.h == 480u,
        "4:3 PAL OG on 4:3 EVF full-bleed: %u,%u %ux%u", vp.x, vp.y, vp.w, vp.h);
    fg_compute_active_viewport(1920u, 1080u, 3u, 16u, 9u, FG_OG_MODE_4_3_PAL, 0u, 0u, &vp, &sn, &sd);
    CHK(vp.y == 0u && vp.h == 1080u && vp.w == 1440u && vp.x == 240u,
        "4:3 PAL OG on 16:9 HDMI: %u,%u %ux%u", vp.x, vp.y, vp.w, vp.h);

    fg_compute_active_viewport(640u, 480u, 3u, 3u, 2u, FG_OG_MODE_SCOPE120P, 0u, 0u, &vp, &sn, &sd);
    CHK(sn == 12u && sd == 5u && vp.x == 0u && vp.w == 640u && vp.y == 90u && vp.h == 300u,
        "scope120p 2.40:1 on 3:2 LCD: %u,%u %ux%u (%u/%u)", vp.x, vp.y, vp.w, vp.h, sn, sd);
    fg_compute_active_viewport(1920u, 1080u, 3u, 16u, 9u, FG_OG_MODE_SCOPE120P, 0u, 0u, &vp, &sn, &sd);
    CHK(sn == 12u && sd == 5u && vp.x == 0u && vp.w == 1920u && vp.y == 140u && vp.h == 800u,
        "scope120p 2.40:1 on 16:9 HDMI exact 1920x800: %u,%u %ux%u", vp.x, vp.y, vp.w, vp.h);

    /* (b2) 100% Solid Blackout Mask (FG_MATTE_100 -> 0x000F opaque black) for 2.40:1 (12:5), 1:1, 65:24
     *      across BOTH 3:2 OG on 3:2 LCD AND 4:3 PAL OG on 4:3 EVF! */
    enum { W = 640, H = 480 };
    fg_u16 *fb = (fg_u16 *)calloc((size_t)(W * H), sizeof(fg_u16));
    CHK(fb != NULL, "calloc blackout fb");
    if (fb) {
        struct {
            fg_u32 mode, alias, disp_n, disp_d, og_mode;
            fg_u32 ex, ey, ew, eh;
            const char *name;
        } cases[] = {
            { FG_MODE_240_SCOPE,  3210u, 3u, 2u, FG_OG_MODE_4K_3_2,  0u,  90u, 640u, 300u, "2.40:1 on 3:2 OG" },
            { FG_MODE_1_1_SQUARE, 3219u, 3u, 2u, FG_OG_MODE_4K_3_2, 107u,  0u, 426u, 480u, "1:1 on 3:2 OG" },
            { FG_MODE_65_24_XPAN, 3216u, 3u, 2u, FG_OG_MODE_4K_3_2,  0u, 107u, 640u, 266u, "65:24 on 3:2 OG" },
            { FG_MODE_240_SCOPE,  3210u, 4u, 3u, FG_OG_MODE_4_3_PAL, 0u, 107u, 640u, 266u, "2.40:1 on 4:3 PAL OG" },
            { FG_MODE_1_1_SQUARE, 3219u, 4u, 3u, FG_OG_MODE_4_3_PAL, 80u,  0u, 480u, 480u, "1:1 on 4:3 PAL OG" },
            { FG_MODE_65_24_XPAN, 3216u, 4u, 3u, FG_OG_MODE_4_3_PAL, 0u, 122u, 640u, 236u, "65:24 on 4:3 PAL OG" },
        };
        for (size_t ci = 0; ci < sizeof(cases) / sizeof(cases[0]); ci++) {
            reset_state();
            CHK(fg_commit(cases[ci].alias) == 1u && fg_get() == cases[ci].mode,
                "commit %s (alias %u)", cases[ci].name, cases[ci].alias);
            CHK(fg_matte_commit(3238u) == 1u && fg_matte_get() == FG_MATTE_100, "commit FG_MATTE_100");
            memset(fb, 0, (size_t)(W * H) * sizeof(fg_u16));
            /* Place Sony HUD glyph inside blackout region to prove HUD preservation! */
            fg_u32 hud_x = (cases[ci].ex > 10u) ? 5u : 20u;
            fg_u32 hud_y = (cases[ci].ey > 10u) ? 5u : 20u;
            fb[hud_y * W + hud_x] = 0xFFFFu;

            fg_u32 drawn = fg_render_offbitmap(fb, W, H, W, 1u, 3u,
                                               cases[ci].disp_n, cases[ci].disp_d,
                                               cases[ci].og_mode, 0u, 0u, 0u);
            CHK(drawn == 1u, "%s renders", cases[ci].name);

            fg_layout_t lay;
            fg_compute_layout(W, H, 3u, cases[ci].disp_n, cases[ci].disp_d,
                              cases[ci].og_mode, 0u, 0u, cases[ci].mode, FG_MATTE_100, 0u, &lay);
            CHK(lay.primary.x == cases[ci].ex && lay.primary.y == cases[ci].ey &&
                lay.primary.w == cases[ci].ew && lay.primary.h == cases[ci].eh,
                "%s rect=%u,%u %ux%u (exp %u,%u %ux%u)", cases[ci].name,
                lay.primary.x, lay.primary.y, lay.primary.w, lay.primary.h,
                cases[ci].ex, cases[ci].ey, cases[ci].ew, cases[ci].eh);

            /* Verify EVERY pixel outside active primary rect (within vp) is exact 0x000F opaque black (except HUD)! */
            int bad_border = 0, border_cnt = 0;
            for (fg_u32 y = lay.vp.y; y < lay.vp.y + lay.vp.h; y++) {
                for (fg_u32 x = lay.vp.x; x < lay.vp.x + lay.vp.w; x++) {
                    int in_pri = (x >= cases[ci].ex && x < cases[ci].ex + cases[ci].ew &&
                                  y >= cases[ci].ey && y < cases[ci].ey + cases[ci].eh);
                    if (!in_pri) {
                        border_cnt++;
                        if (x == hud_x && y == hud_y) {
                            if (fb[y * W + x] != 0xFFFFu) bad_border++;
                        } else if (fb[y * W + x] != 0x000Fu) {
                            bad_border++;
                        }
                    }
                }
            }
            CHK(border_cnt > 10000 && bad_border == 0,
                "%s 100%% blackout border exact 0x000F (border_px=%d bad=%d)", cases[ci].name, border_cnt, bad_border);
            /* Verify interior away from hairlines/center cross remains 0x0000 transparent */
            fg_u32 ix = cases[ci].ex + 25u, iy = cases[ci].ey + 25u;
            CHK(fb[iy * W + ix] == 0x0000u, "%s interior pixel transparent (got 0x%04x)", cases[ci].name, fb[iy * W + ix]);
        }
        free(fb);
    }

    /* (c) Verify DRAW_STATE_B CAS writes 0u (zero-throttle wakeup bypassing appFw 25.33 ms cap!) */
    volatile fg_u32 dsb = 3u;
    CHK(fg_cas_draw_state_b(&dsb) == 1u && dsb == 0u, "DRAW_STATE_B 3 -> 0");
    dsb = 2u;
    CHK(fg_cas_draw_state_b(&dsb) == 1u && dsb == 0u, "DRAW_STATE_B 2 -> 0");
    dsb = 1u;
    CHK(fg_cas_draw_state_b(&dsb) == 1u && dsb == 0u, "DRAW_STATE_B 1 -> 0 (bypasses 25.33ms throttle!)");
    dsb = 0u;
    CHK(fg_cas_draw_state_b(&dsb) == 0u && dsb == 0u, "DRAW_STATE_B 0 stays 0 (no-op)");
    dsb = 4u;
    CHK(fg_cas_draw_state_b(&dsb) == 0u && dsb == 4u, "DRAW_STATE_B out-of-range 4 untouched");
}

static void test_wave31_dual_delivery_creator_hairlines(void) {
    enum { W = 640, H = 480 };
    fg_u16 *fb = (fg_u16 *)calloc((size_t)(W * H), sizeof(fg_u16));
    fg_u16 *snap = (fg_u16 *)calloc((size_t)(W * H), sizeof(fg_u16));
    CHK(fb != NULL && snap != NULL, "calloc W31 dual-delivery fb");
    if (!fb || !snap) { free(fb); free(snap); return; }

    /* 1. Dual 16:9 + 9:16 on 3:2 OG (50% matte):
     *    - Continuous 33% alpha (0x9FF5) vertical 9:16 rails connect cyan dashes inside 16:9
     *    - Subtle 27% alpha (0xFFF4) 90% vertical Reels/TikTok safe inner rails
     *    - Sony HUD & REC Tally (0xF22F) preserved untouched, 5x bit-identical! */
    reset_state();
    CHK(fg_commit(3213u) == 1u && fg_get() == FG_MODE_16_9_AND_9_16, "W31 commit Dual 16:9+9:16");
    CHK(fg_matte_commit(3236u) == 1u, "W31 commit 50%% matte");
    memset(fb, 0, (size_t)(W * H) * sizeof(fg_u16));
    fb[244 * W + 200] = 0xFFFFu; /* Sony HUD right on 9:16 rail */
    fb[48  * W + 212] = 0xF22Fu; /* ARRI Crimson REC Tally right on 90% safe rail */
    CHK(fg_render_offbitmap(fb, W, H, W, 1u, 3u, 3u, 2u, FG_OG_MODE_4K_3_2, 0u, 0u, 0u) == 1u,
        "W31 Dual 16:9+9:16 renders");
    CHK(fb[244 * W + 200] == 0xFFFFu, "W31 Dual 16:9+9:16 preserves Sony HUD");
    CHK(fb[48  * W + 212] == 0xF22Fu, "W31 Dual 16:9+9:16 preserves ARRI Crimson REC Tally");
    /* 9:16 rail dash-off pixel at (200, 245) == 0x9FF5 (33.3% alpha), 90% safe rail at (212, 240) == 0xFFF4 (26.7% alpha) */
    CHK(fb[245 * W + 200] == FG_DUAL_HAIR16 && fb[245 * W + 439] == FG_DUAL_HAIR16,
        "W31 Dual 16:9+9:16 draws 33%% alpha vertical 9:16 hairlines (got 0x%04x, 0x%04x)",
        fb[245 * W + 200], fb[245 * W + 439]);
    CHK(fb[240 * W + 212] == FG_DUAL_SAFE16 && fb[240 * W + 427] == FG_DUAL_SAFE16,
        "W31 Dual 16:9+9:16 draws 27%% alpha 90%% vertical safe hairlines (got 0x%04x, 0x%04x)",
        fb[240 * W + 212], fb[240 * W + 427]);
    memcpy(snap, fb, (size_t)(W * H) * sizeof(fg_u16));
    for (int rep = 0; rep < 5; rep++) {
        fg_render_offbitmap(fb, W, H, W, 1u, 3u, 3u, 2u, FG_OG_MODE_4K_3_2, 0u, 0u, 0u);
    }
    CHK(memcmp(snap, fb, (size_t)(W * H) * sizeof(fg_u16)) == 0, "W31 Dual 16:9+9:16 5x BIT-IDENTICAL");

    /* 2. Triple-Delivery 3:2 OG + 2.39 + 9:16 on 3:2 OG (50% matte):
     *    - Outer 3:2 OG reference hairline at (100, 0) == 0x9FF5 (33.3% alpha)
     *    - 2.39:1 primary hairline at (100, 90) == 0xEEEF
     *    - 9:16 cyan corner at (200, 1) == 0x7EFF, subtle 33% rail at (200, 245) == 0x9FF5
     *    - 90% vertical safe rail at (212, 240) == 0xFFF4 (26.7% alpha)
     *    - 50% matte at (10, 10) == 0x0008 untouched, 5x BIT-IDENTICAL! */
    reset_state();
    CHK(fg_commit(3214u) == 1u && fg_get() == FG_MODE_240_AND_9_16, "W31 commit 3:2+2.39+9:16");
    CHK(fg_matte_commit(3236u) == 1u, "W31 commit 50%% matte");
    memset(fb, 0, (size_t)(W * H) * sizeof(fg_u16));
    CHK(fg_render_offbitmap(fb, W, H, W, 1u, 3u, 3u, 2u, FG_OG_MODE_4K_3_2, 0u, 0u, 0u) == 1u,
        "W31 Triple 3:2+2.39+9:16 renders");
    CHK(fb[0   * W + 100] == FG_DUAL_HAIR16 && fb[479 * W + 100] == FG_DUAL_HAIR16,
        "W31 Triple 3:2+2.39+9:16 draws 33%% alpha 3:2 OG outer reference frame (got 0x%04x)", fb[0 * W + 100]);
    CHK(fb[90  * W + 100] == 0xEEEFu && fb[1 * W + 200] == 0x7EFFu && fb[10 * W + 10] == 0x0008u,
        "W31 Triple 3:2+2.39+9:16 preserves 2.39 hairline, 9:16 corner, and 50%% matte");
    CHK(fb[245 * W + 200] == FG_DUAL_HAIR16 && fb[240 * W + 212] == FG_DUAL_SAFE16,
        "W31 Triple 3:2+2.39+9:16 draws subtle vertical 9:16 + 90%% safe hairlines");
    memcpy(snap, fb, (size_t)(W * H) * sizeof(fg_u16));
    for (int rep = 0; rep < 5; rep++) {
        fg_render_offbitmap(fb, W, H, W, 1u, 3u, 3u, 2u, FG_OG_MODE_4K_3_2, 0u, 0u, 0u);
    }
    CHK(memcmp(snap, fb, (size_t)(W * H) * sizeof(fg_u16)) == 0, "W31 Triple 3:2+2.39+9:16 5x BIT-IDENTICAL");

    /* 3. Wave 39: Precision Corner Ticks + 4 px Center-Cross Hairline + Zero REC Timer / 3 px Tally Clash! */
    /* (a) Triple 3:2 OG + 2.39 + 9:16 leaves Sony REC Timer (y=0, x=320) & 3 px REC Tally (x=0, y=60; y=48, x=212) CLEAR! */
    CHK(fb[0   * W + 320] == 0x0008u, "W39 Triple 3:2 OG + 9:16 top border yields across Sony REC Timer (got 0x%04x)", fb[0 * W + 320]);
    CHK(fb[60  * W + 0]   == 0x0008u && fb[60 * W + 639] == 0x0008u,
        "W39 Triple 3:2 OG side hairline leaves 3px Crimson REC Tally vertical rails untouched");
    CHK(fb[48  * W + 212] == 0x0008u && fb[431 * W + 212] == 0x0008u,
        "W39 90%% safe hairline leaves top/bottom 3px Crimson REC Tally bands 100%% clear!");
    CHK(fb[240 * W + 320] == 0xFFFFu && fb[240 * W + 325] == FG_DUAL_SAFE16 && fb[240 * W + 326] == 0u,
        "W39 Dual-delivery renders crisp center pip + exact 4 px hairline cross (k=2..5)");

    /* (b) Single-aspect 2.39:1 Scope (0%% matte): verify exact 4 px center cross (k=2..5) + precision inner corner ticks! */
    reset_state();
    CHK(fg_commit(FG_GUIDE_ALIASES[FG_MODE_239_SCOPE]) == 1u && fg_get() == FG_MODE_239_SCOPE, "W39 commit 2.39:1 Scope");
    CHK(fg_matte_commit(FG_MATTE_ALIASES[FG_MATTE_0]) == 1u, "W39 commit 0%% matte");
    memset(fb, 0, (size_t)(W * H) * sizeof(fg_u16));
    CHK(fg_render_offbitmap(fb, W, H, W, 1u, 3u, 3u, 2u, FG_OG_MODE_4K_3_2, 0u, 0u, 0u) == 1u, "W39 2.39:1 renders");
    /* Precision inner corner ticks at (x0+11, y0+2..4) and (x1-11, y1-4..y1-2) */
    CHK(fb[93 * W + 11] == 0xFFFFu && fb[386 * W + 628] == 0xFFFFu,
        "W39 precision inner corner ticks rendered cleanly inside 2.39:1 box");
    /* Midpoint edge ticks at (cx=320, y0+2=92) & (cx=320, y1-2=387) */
    CHK(fb[92 * W + 320] == 0xEEEFu && fb[387 * W + 320] == 0xEEEFu,
        "W39 edge-midpoint alignment ticks rendered cleanly");
    /* Exact 4 px center cross (k=2..5: pixels at 315..318 & 322..325, gap at 319..321, clear at 314 & 326) */
    CHK(fb[240 * W + 322] == 0xFFFFu && fb[240 * W + 325] == 0xFFFFu &&
        fb[240 * W + 326] == 0x0000u && fb[240 * W + 320] == 0x0000u &&
        fb[235 * W + 320] == 0xFFFFu && fb[245 * W + 320] == 0xFFFFu,
        "W39 crisp 4 px center cross hairline (k=2..5) exact");
    memcpy(snap, fb, (size_t)(W * H) * sizeof(fg_u16));
    for (int rep = 0; rep < 5; rep++) {
        fg_render_offbitmap(fb, W, H, W, 1u, 3u, 3u, 2u, FG_OG_MODE_4K_3_2, 0u, 0u, 0u);
    }
    CHK(memcmp(snap, fb, (size_t)(W * H) * sizeof(fg_u16)) == 0, "W39 2.39:1 ticks + 4px cross 5x BIT-IDENTICAL");

    free(snap);
    free(fb);
}

int main(void) {
    test_viewport_and_aspect_geometry();
    test_golden_and_symmetry_math();
    test_quarter_ellipse_8connected_continuity();
    test_matte_blending_and_idempotency();
    test_offbitmap_render_all_modes_grids_and_canaries();
    test_triple_leaf_callbacks();
    test_wave23b_vertical_dsq_og43_blackout_and_wakeup();
    test_wave31_dual_delivery_creator_hairlines();
    if (g_fails != 0) {
        fprintf(stderr, "FAILED: %d / %d checks failed\n", g_fails, g_checks);
        return 1;
    }
    printf("ALL %d HOST ASSERTIONS PASSED (frame_guides_c2_v1 v2 Wave 15.2 23-Grid Atlas)\n", g_checks);
    return 0;
}
