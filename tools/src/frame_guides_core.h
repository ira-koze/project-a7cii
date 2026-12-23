/*
 * frame_guides_core.h — Wave 15.2 Master 23-Grid Composition Atlas, Dual-Aspect Cinema Frame Guides
 *                       & HUD-Preserving NEON Matte Shading
 * Target: Sony ILCE-7CM2 (a7C II, Ver. 2.01), 100% volatile RAM-only (0 NVRAM, 0 RX cave).
 */
#ifndef FRAME_GUIDES_CORE_H
#define FRAME_GUIDES_CORE_H

#ifndef HOST_TEST
typedef unsigned long      fg_u64;
typedef long               fg_i64;
#else
typedef unsigned long long fg_u64;
typedef long long          fg_i64;
#endif
typedef unsigned int       fg_u32;
typedef int                fg_i32;
typedef unsigned short     fg_u16;
typedef unsigned char      fg_u8;

#define FG_MAGIC          0x44474D46u /* 'FMGD' */
#define FG_VERSION        2u          /* v2: Leaf 1 Guides + Leaf 2 Matte + Leaf 3 23-Grid Atlas */

#define FG_NMODES         12u
#define FG_NMATTE         6u
#define FG_NGRIDS         23u
#define FG_DEFAULT_MATTE  2u /* 50% Matte (ARRI / FX6 standard) */

/* Exact golden ratio fixed-point constants (scale = 1,000,000; 381966 + 618034 == 1000000):
 *   1 / phi       = 0.618033988749895 -> 618034 / 1000000
 *   1 - (1 / phi) = 0.381966011250105 -> 381966 / 1000000 */
#define FG_PHI_SCALE      1000000ULL
#define FG_PHI_INV        618034ULL
#define FG_PHI_COMP       381966ULL

/* Open Gate / CinemaScope mode encodings passed into fg_compute_active_viewport / fg_render_offbitmap */
#define FG_OG_MODE_OFF_16_9   0u /* Stock 16:9 Movie */
#define FG_OG_MODE_4K_3_2     1u /* 4K 3:2 Open Gate */
#define FG_OG_MODE_57K_3_2    2u /* 5.7K 3:2 Open Gate */
#define FG_OG_MODE_69K_240    3u /* 6.9K 2.40:1 CinemaScope */
#define FG_OG_MODE_57K_240    4u /* 5.7K 2.40:1 CinemaScope */
#define FG_OG_MODE_4K_240     5u /* 4K 2.40:1 CinemaScope */
#define FG_OG_MODE_4_3_PAL    6u /* PAL 5.7K 4:3 Open Gate */
#define FG_OG_MODE_SCOPE120P  7u /* Wave 22 2.40:1 CinemaScope 120p/100p */

/* Leaf 1: Cinema Frame Guides (0x05a59068, didx=0x42c, grp=1055, rows 3209..3220) */
typedef enum {
    FG_MODE_OFF           = 0,  /* 3209: Off */
    FG_MODE_240_SCOPE     = 1,  /* 3210: 2.40:1 Scope (exact 12:5) */
    FG_MODE_239_SCOPE     = 1,  /* legacy alias for 2.40:1 Scope */
    FG_MODE_185_CINEMA    = 2,  /* 3211: 1.85:1 Cinema */
    FG_MODE_16_9          = 3,  /* 3212: 16:9 Broadcast */
    FG_MODE_16_9_AND_9_16 = 4,  /* 3213: Dual 16:9 + 9:16 (subtle 33%/27% alpha vertical 9:16 safe hairlines) */
    FG_MODE_240_AND_9_16  = 5,  /* 3214: 3:2 + 2.39 + 9:16 Triple-Delivery (3:2 OG + 2.39 Scope + 9:16 safe) */
    FG_MODE_239_AND_9_16  = 5,  /* legacy alias */
    FG_MODE_240_AND_4_5   = 6,  /* 3215: 2.40 + 4:5 Dual */
    FG_MODE_239_AND_4_5   = 6,  /* legacy alias */
    FG_MODE_65_24_XPAN    = 7,  /* 3216: 65:24 XPAN (full blackout capable) */
    FG_MODE_9_16_VERT     = 8,  /* 3217: 9:16 Vertical (+ 90% safe) */
    FG_MODE_4_5_PORTRAIT  = 9,  /* 3218: 4:5 Portrait (+ 90% safe) */
    FG_MODE_1_1_SQUARE    = 10, /* 3219: 1:1 Square (medium-format blackout capable) */
    FG_MODE_ACTION_TITLE  = 11, /* 3220: 90% Action + 80% Title Safe + Thirds */
} fg_mode_t;

/* Leaf 2: Frame Guide Matte Opacity (0x05a53430, didx=0x42e, grp=1057, rows 3234..3239) */
typedef enum {
    FG_MATTE_0            = 0, /* 3234: Lines Only (0%) */
    FG_MATTE_25           = 1, /* 3235: 25% Matte (A=4/15, 0x40) */
    FG_MATTE_50           = 2, /* 3236: 50% Matte (A=8/15, 0x80) [Default] */
    FG_MATTE_75           = 3, /* 3237: 75% Matte (A=12/15, 0xC0) */
    FG_MATTE_100          = 4, /* 3238: 100% Solid (A=15/15, 0xFF) */
    FG_MATTE_50_THIRDS    = 5, /* 3239: 50% Matte + 3x3 Rule-of-Thirds inside primary */
} fg_matte_t;

/* Leaf 3: Master 23-Grid Composition Atlas (0x05a86b50, didx=0x166, grp=357, native exclusive rows 1188..1210) */
typedef enum {
    FG_GRID_OFF            = 0,  /* 1188: Off */
    FG_GRID_THIRDS         = 1,  /* 1189: Rule of Thirds (classic 3x3) */
    FG_GRID_GOLDEN_SECTION = 2,  /* 1190: Golden Section (Phi 1:0.618:1) */
    FG_GRID_SPIRAL_R       = 3,  /* 1191: Spiral Section (R) (Golden spiral right + ticks) */
    FG_GRID_SPIRAL_L       = 4,  /* 1192: Spiral Section (L) (Golden spiral left + ticks) */
    FG_GRID_FIB_MATRIX     = 5,  /* 1193: Fibonacci Matrix (recursive golden subdivision grid) */
    FG_GRID_DYN_SYM        = 6,  /* 1194: Dynamic Symmetry (Baroque+Sinister+4 reciprocals) */
    FG_GRID_DIAG_PHI       = 7,  /* 1195: Diagonal Phi Grid (8 corner-to-Phi diagonals) */
    FG_GRID_GOLD_TRI_R     = 8,  /* 1196: Golden Tri (R) (TL->BR + TR/BL 90 deg) */
    FG_GRID_GOLD_TRI_L     = 9,  /* 1197: Golden Tri (L) (TR->BL + TL/BR 90 deg) */
    FG_GRID_HARM_TRI       = 10, /* 1198: Harmonious Tri (Baroque+Sinister nested triangles) */
    FG_GRID_COMPOUND_S     = 11, /* 1199: Compound Curve (S) (Hogarth S-curve Bezier spline) */
    FG_GRID_PYRAMID        = 12, /* 1200: Pyramid (stable triangle + golden horizon) */
    FG_GRID_CIRCULAR       = 13, /* 1201: Circular (inscribed golden medallion + inner ring) */
    FG_GRID_L_ARRANGEMENT  = 14, /* 1202: L-Arrangement (left vertical + base horizontal L) */
    FG_GRID_RADIAL         = 15, /* 1203: Radial (12 radiating 30-deg spokes + center hub) */
    FG_GRID_DIAGONAL       = 16, /* 1204: Diagonal (X diagonals + four 45-deg corner lines) */
    FG_GRID_V_ARRANGEMENT  = 17, /* 1205: V-Arrangement (inverted V converging + inner V) */
    FG_GRID_FOCAL_MASS     = 18, /* 1206: Focal Mass (golden weight zone + counter-balance) */
    FG_GRID_CROSS          = 19, /* 1207: Cross (precision full crosshair + golden ticks) */
    FG_GRID_VANISHING_PT   = 20, /* 1208: Vanishing Point (horizon + 8 converging rays) */
    FG_GRID_FRAMING_DEPTH  = 21, /* 1209: Framing Depth (85%/62%/38% nested depth frames) */
    FG_GRID_LEADING_LINES  = 22, /* 1210: Leading Lines (converging lines to golden horizon) */
} fg_grid_t;

/* 64-byte Level 37 PIC block header at offset 0x00 of frame_guides_c2_v1 pb_block.
 * fg_avail is pinned at offset 0x40 (.text.1avail) so xpan_stills_c2_v1 computes
 * blk = *(appFw + 0x05a59068 + 0xa8) & ~0xfffULL, checks magic/version/base/e_avail,
 * and invokes (blk + e_render)(...) lock-free with 0 B new appFw.so RX cave! */
struct fg_hdr {
    fg_u32 magic;          /* +0x00: FG_MAGIC ('FMGD') */
    fg_u32 version;        /* +0x04: 2 */
    fg_u64 base;           /* +0x08: appFw.so load base (filled by L37 loader) */
    fg_u64 data;           /* +0x10: 4096 B RW volatile data page (filled by L37 loader) */
    fg_u32 e_avail;        /* +0x18: offset of fg_avail (0x40) */
    fg_u32 e_get;          /* +0x1c: offset of fg_get (Leaf 1) */
    fg_u32 e_set;          /* +0x20: offset of fg_set (Leaf 1) */
    fg_u32 e_commit;       /* +0x24: offset of fg_commit (Leaf 1) */
    fg_u32 e_grid_get;     /* +0x28: offset of fg_grid_get (Leaf 3) */
    fg_u32 nrows;          /* +0x2c: 12 */
    fg_u32 e_cond;         /* +0x30: offset of fg_cond */
    fg_u32 e_render;       /* +0x34: offset of fg_render_offbitmap */
    fg_u32 e_matte_get;    /* +0x38: offset of fg_matte_get (Leaf 2) */
    fg_u32 e_matte_commit; /* +0x3c: offset of fg_matte_commit (Leaf 2) */
};

/* Callback signature invoked lock-free from xpan_stills_c2_v1::xpan_hook_draw_fb */
typedef fg_u32 (*fg_render_fn_t)(
    void *dst_virt, fg_u32 bmp_w, fg_u32 bmp_h, fg_u32 rowpx, fg_u32 fmt,
    fg_u32 sm, fg_u32 disp_num, fg_u32 disp_den,
    fg_u32 og_mode, fg_u32 dsq_idx, fg_u32 xpan_mode, fg_u32 fc_active);

typedef struct {
    fg_u32 x;
    fg_u32 y;
    fg_u32 w;
    fg_u32 h;
} fg_rect_t;

typedef struct {
    fg_i32 x0, y0, x1, y1;
} fg_seg_t;

typedef struct {
    fg_u32 vx1, vx2;       /* vertical Phi lines at 0.381966 & 0.618034 of width */
    fg_u32 hy1, hy2;       /* horizontal Phi lines at 0.381966 & 0.618034 of height */
} fg_phi_geom_t;

typedef struct {
    fg_seg_t diag[8];      /* 8 corner-to-golden-edge diagonals intersecting at all 4 Phi points */
    fg_u32   px[2], py[2]; /* exact 4 Phi power intersections (px[i], py[j]) */
} fg_diag_phi_geom_t;

typedef struct {
    fg_seg_t baroque;      /* BL -> TR main diagonal */
    fg_seg_t sinister;     /* TL -> BR main diagonal */
    fg_seg_t recip[4];     /* 4 corner perpendiculars (exact 90 deg to opposite main diagonal) */
    fg_u32   is_portrait;  /* 0: W>=H (x_recip = H^2/W), 1: H>W (y_recip = W^2/H) */
    fg_u32   recip_len;    /* x_recip (landscape) or y_recip (portrait) */
} fg_dyn_sym_geom_t;

typedef struct {
    fg_seg_t main_diag;    /* TL->BR (R) or TR->BL (L) */
    fg_seg_t perp[2];      /* two perpendiculars from remaining corners onto main_diag at 90 deg */
    fg_i32   foot_x[2];    /* exact perpendicular feet on main_diag */
    fg_i32   foot_y[2];
} fg_gold_tri_geom_t;

typedef struct {
    fg_i32 cx, cy;         /* quarter-ellipse center */
    fg_u32 rx, ry;         /* integer semi-axes */
    fg_i32 sx_dir, sy_dir; /* quadrant direction signs in {-1, +1} */
    fg_i32 start_x, start_y;
    fg_i32 end_x, end_y;
    fg_seg_t cut;          /* golden-rectangle subdivision line */
} fg_spiral_arc_t;

#define FG_SPIRAL_MAX_ARCS 8u

typedef struct {
    fg_u32          narcs;
    fg_spiral_arc_t arcs[FG_SPIRAL_MAX_ARCS];
    fg_i32          eye_x, eye_y;
} fg_spiral_geom_t;

#define FG_CURVE_SAMPLES 65u /* t = 0..64 inclusive (64 segments) */

typedef struct {
    fg_i32 x[FG_CURVE_SAMPLES];
    fg_i32 y[FG_CURVE_SAMPLES];
    fg_i32 crest_x, crest_y;
    fg_i32 mid_x, mid_y;
    fg_i32 trough_x, trough_y;
} fg_curve_geom_t;

typedef struct {
    fg_i32   cx, cy;
    fg_u32   hub_r;
    fg_seg_t spokes[12];   /* 12 rays at exact 30-degree steps from hub edge to frame edge */
} fg_radial_geom_t;

typedef struct {
    fg_rect_t vp;           /* active video viewport inside OffBitmap */
    fg_rect_t primary;      /* primary frame guide rect (governs matte shading) */
    fg_rect_t secondary;    /* optional secondary dual-aspect or title-safe rect */
    fg_rect_t grid_rect;    /* target rect for Composition Grid (primary when active, else vp) */
    fg_u32    has_primary;
    fg_u32    has_secondary;
    fg_u32    has_thirds;
    fg_u32    has_grid;
    fg_u32    grid_mode;
    fg_u32    has_center_cross;
    fg_u32    has_center_dot;
    fg_u32    secondary_is_title_safe;
    fg_u32    matte_allowed; /* 0 when fc_active or xpan solid bars or lines-only/thirds/safe */
} fg_layout_t;

#endif
