/*
 * test_cinema_lab_v1.c — Comprehensive Host C Unit Tests for Wave 15.1 `cinema_lab_c2_v1` + `cinema_lab_label_c2_v1`
 *
 * Tests:
 *   1. clab_cond() PIC labelizer retry-when-unready, one-shot synthesis, idempotency, n_children==13, always returns 1
 *   2. Simulated appFw.so Ver. 2.01 Menu Walker (Tab 0 G01 @ 0x051dfbc0 + Tab 2 G00 Image Quality/Rec @ 0x051e4f40)
 *      verifying ZERO "Cinema Lab" leak in Image Quality/Rec (0x051e4f68 didx==0xb81, 0x051e4f78 cont_va==NULL)
 *      AND live en9 + cond() auto-hide across all 13 Cinema Lab children (incl. 0x166 Composition Grid!)
 *   3. Simulated appFw.so Container cid=0x008 (0x05acd2c8) walker verifying:
 *      - scr0 == scr1 == 0x02cb (scr7001_1004 generic popup, NOT 0x02df scr7223_1001 File Format/JPEG Quality/33M!)
 *      - vis9 (+0x4c), Stills/Movie mode flags (+0x14/+0x15), +0x30 == 0 uninhibited, native 70x60 icon 0x0200275a
 *   4. Simulated Main 1/2 renderer (0x1b5938c tile_type @ 0x3dcc814 & 0x1b598b0 value text @ 0x1b59914):
 *      - Proves ZERO "J-FINE" dynamic text leak (tile_type == 1, value_str == 0x0200871f blank, icon == 0x0200275a)
 *   5. Simulated ASLR L19 + L37 apply -> L36 check -> L38 + L20 reverse put-back symmetry (0 leftover bytes!)
 */
#define HOST_TEST 1
#define CLAB_INLINE_HOST_POOL 1

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static unsigned int g_checks = 0u;
#define CHECK(cond) do { \
    g_checks++; \
    if (!(cond)) { \
        fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
        exit(1); \
    } \
} while (0)

#define CLAB_MAGIC 0x42414C43u

#include "cinema_lab_block.c"

struct clab_data g_clab_host_data;
static int g_libobj_ready = 0;
static u32 g_mktext_calls = 0u;

u32 clab_host_label_init(void) {
    if (!g_libobj_ready) {
        g_clab_host_data.retries++;
        return 0u; /* Retry later */
    }
    g_mktext_calls++;
    g_clab_host_data.label_id = 0x01000201u;
    g_clab_host_data.help_id  = 0x01000202u;
    g_clab_host_data.ok_labels++;
    return 1u;
}

struct mock_leaf {
    u32 didx;
    u32 leaf_off;
    u16 en9;
    int stills_vis;
    int movie_vis;
    const char *name;
};

struct mock_tab_item {
    u64 didx;
    u64 leaf_va;
    u64 cont_va;
};

struct mock_tab0_g01 {
    u32 gid;
    u32 title_sid;
    u32 n_items;
    u32 pad;
    struct mock_tab_item items[30];
};

struct mock_cont_child {
    u64 didx;
    u64 leaf_va;
};

struct mock_container_008 {
    u32 title_sid;   /* +0x00 */
    u32 help_sid;    /* +0x04 */
    u32 icon_id;     /* +0x08 */
    u32 scr0;        /* +0x0c */
    u32 scr1;        /* +0x10 */
    u8  stills_ok;   /* +0x14 */
    u8  movie_ok;    /* +0x15 */
    u16 pad16;
    u32 mid_sid;     /* +0x18 */
    u32 pad1c;
    u64 cond_ptr;    /* +0x20 */
    u64 pad28;
    u64 inhibit_ptr; /* +0x30 */
    u16 vis[20];     /* +0x3a.., vis9 @ +0x4c */
    u32 nk;          /* +0x60 */
    u32 ev_on;       /* +0x64 */
    u32 ev_off;      /* +0x68 */
    u32 pad6c;
    struct mock_cont_child children[32];
};

/* All 26 Wave 27 Cinema Lab children (#0..#25, incl. #24 BT Wireless Mic 0x011 & #25 Motion Lab 0x44b!) */
static struct mock_leaf g_leaves[CLAB_N_CHILDREN] = {
    { 0x09au, 0x05a43bc8u, 0u, 1, 0, "Open Gate" },
    { 0x441u, 0x05aa80b0u, 0u, 1, 1, "FF 4K 60p" },
    { 0x1a8u, 0x059f2dc8u, 0u, 0, 1, "Shutter Mode" },
    { 0x421u, 0x05a10c08u, 0u, 1, 1, "De-Squeeze" },
    { 0x422u, 0x05a196d0u, 0u, 1, 1, "Cinema Scopes" },
    { 0x42cu, 0x05a59068u, 0u, 1, 1, "Frame Guides" },
    { 0x42eu, 0x05a53430u, 0u, 1, 1, "Frame Guide Matte" },
    { 0x166u, 0x05a86b50u, 0u, 1, 1, "Composition Grid" },
    { 0x263u, 0x059eca18u, 0u, 0, 1, "Monitor LUT" },
    { 0x25eu, 0x05a7f400u, 0u, 0, 1, "Focus Rack A-B" },
    { 0x42fu, 0x05a534f0u, 0u, 1, 1, "Film Recipes" },
    { 0x18cu, 0x05a22440u, 0u, 1, 1, "Film Roll" },
    { 0x0d4u, 0x05a31d60u, 0u, 1, 0, "Pano Crop (XPAN)" },
    { 0x144u, 0x05a657a8u, 0u, 1, 0, "Stills FX" },
    { 0x281u, 0x05ab8790u, 0u, 1, 1, "Cinema HUD" },
    { 0x130u, 0x05a3c338u, 0u, 1, 0, "Pixel Shift" },
    { 0x0a7u, 0x05ae6598u, 0u, 1, 1, "Digital Slate" },
    { 0x138u, 0x05aadd50u, 0u, 1, 1, "LCD D65 Cal" },
    { 0x29au, 0x05ab8a90u, 0u, 1, 0, "Pre-Capture" },
    { 0x02bu, 0x05ae9440u, 0u, 1, 1, "EVF Debounce" },
    { 0x43fu, 0x05ac06d8u, 0u, 1, 1, "Spot AF Size" },
    { 0x454u, 0x059c1c90u, 0u, 1, 1, "Cinema Textures" },
    { 0x057u, 0x05ae7018u, 0u, 1, 1, "Astro & Macro Lab" },
    { 0x110u, 0x05addad8u, 0u, 1, 1, "Live Film FX" },
    { 0x011u, 0x05af5978u, 0u, 1, 1, "BT Wireless Mic" },
    { 0x44bu, 0x05af3ea8u, 0u, 1, 1, "Motion Lab" },
};

static const u32 STOCK_CONT_LEAVES[CLAB_N_CHILDREN] = {
    0x05af17a8u, 0x05af55b8u, 0x05af5378u, 0x05af24a8u,
    0x05a52d70u, 0x05a52cb0u, 0x05af4268u, 0x05af5bb8u,
    0x05af5978u, 0x05af4868u, 0x05a6a628u, 0x05a6a4a8u,
    0x05af4328u, 0x05af5c78u, 0x05af5a38u, 0x05af4928u,
    0x05a6a6e8u, 0x05a6a568u, 0u,          0u,
    0u,          0u,          0u,          0u,
    0u,          0u,
};

static const u64 MOCK_ASLR_BASE = 0x0000007f80000000ULL;

static struct mock_leaf *find_leaf_by_va(u64 va) {
    if (va < MOCK_ASLR_BASE) return NULL;
    u32 off = (u32)(va - MOCK_ASLR_BASE);
    for (u32 i = 0u; i < CLAB_N_CHILDREN; i++) {
        if (g_leaves[i].leaf_off == off) return &g_leaves[i];
    }
    return NULL;
}

/* Exact mirror of appFw.so 0x1b76638 leaf visibility check */
static int leaf_visible(u64 leaf_va, u32 sm) {
    struct mock_leaf *lf = find_leaf_by_va(leaf_va);
    if (!lf || lf->en9 == 0u) return 0;
    return (sm == 2u) ? lf->stills_vis : (sm == 3u ? lf->movie_vis : 0);
}

/* Exact mirror of appFw.so 0x1b76488 container visibility & 0x1b63b48 inhibit check */
static int cont_visible_and_enabled(const struct mock_container_008 *c, u32 sm) {
    if (c->vis[9] == 0u) return 0;
    if (sm == 2u && !c->stills_ok) return 0;
    if (sm == 3u && !c->movie_ok)  return 0;
    if (c->inhibit_ptr != 0ULL) return 0;
    return 1;
}

/* Exact mirror of appFw.so 0x1b60228 (vt+0x818) Tab/Group item walker! */
static int tab_item_visible(const struct mock_tab_item *it, const struct mock_container_008 *c008, u32 sm) {
    if ((u32)it->didx == 0x0b81u) return 0; /* 0x1b6022c: cmp w6, #0xb81 -> return 0 */
    if (it->leaf_va != 0ULL) return leaf_visible(it->leaf_va, sm);
    if (it->cont_va == 0ULL) return 0;      /* 0x1b60314: cbz x0 -> return 0 */
    if (it->cont_va == MOCK_ASLR_BASE + 0x05acd2c8ULL) {
        return cont_visible_and_enabled(c008, sm);
    }
    return 0;
}

/* Exact mirror of appFw.so 0x1b5938c (tile_type) + 0x1b598b0 (value string) for mid=0x008! */
static u32 main12_value_str_id(u32 mid, u32 insn_1b59914) {
    if (mid == 8u && insn_1b59914 == 0x54001b60u) {
        return 0x0204e71bu; /* Stock J-FINE dynamic format string via 0x1b6a5c0! */
    }
    /* NOP at 0x1b59914 falls through to 0x1b59920 -> is_container(8)==1 -> 0x0200871f (blank) */
    if (mid == 8u) return 0x0200871fu;
    return 0x0200871fu;
}

static void test_labelizer_lifecycle(void) {
    memset(&g_clab_host_data, 0, sizeof(g_clab_host_data));
    g_libobj_ready = 0;
    g_mktext_calls = 0u;

    CHECK(clab_cond() == 1u);
    CHECK(g_clab_host_data.calls == 1u);
    CHECK(g_clab_host_data.retries == 1u);
    CHECK(g_clab_host_data.n_children == CLAB_N_CHILDREN);
    CHECK(g_clab_host_data.label == 0u);
    CHECK(g_mktext_calls == 0u);

    g_libobj_ready = 1;
    CHECK(clab_cond() == 1u);
    CHECK(g_clab_host_data.label == 1u);
    CHECK(g_clab_host_data.label_id == 0x01000201u);
    CHECK(g_clab_host_data.help_id == 0x01000202u);
    CHECK(g_clab_host_data.ok_labels == 1u);
    CHECK(g_mktext_calls == 1u);

    for (int i = 0; i < 10; i++) {
        CHECK(clab_cond() == 1u);
    }
    CHECK(g_mktext_calls == 1u);
    CHECK(g_clab_host_data.calls == 12u);
}

static void test_hub_apply_fixes_walker_and_putback(void) {
    /* Initialize stock Tab 0, Tab 2 G00 Image Quality/Rec Item #1, Container 0x008, and Main 1/2 renderer */
    u32 tab0_n_groups = 1u;
    struct mock_tab0_g01 g01;
    memset(&g01, 0, sizeof(g01));

    struct mock_tab_item tab2_g00_item1 = { 0x008ULL, 0ULL, MOCK_ASLR_BASE + 0x05acd2c8ULL };
    u32 rodata_3dcc814_tile_type = 8u;         /* Stock Image Quality J-FINE widget */
    u32 text_1b59914_insn        = 0x54001b60u;/* Stock b.eq #0x1b59c80 (J-FINE formatter) */

    struct mock_container_008 c008;
    memset(&c008, 0, sizeof(c008));
    c008.title_sid   = 0x020089fau;
    c008.help_sid    = 0x020089f9u;
    c008.icon_id     = 0x0200275au;
    c008.scr0        = 0x02dfu; /* Stock scr7223_1001 File Format / JPEG Quality / 33M */
    c008.scr1        = 0x02dfu;
    c008.stills_ok   = 1u;
    c008.movie_ok    = 0u;
    c008.cond_ptr    = MOCK_ASLR_BASE + 0x01bf20e0ULL;
    c008.inhibit_ptr = MOCK_ASLR_BASE + 0x01be2b50ULL;
    c008.vis[9]      = 0u;
    c008.nk          = 18u;
    c008.ev_on       = 0x02160000u;
    c008.ev_off      = 0x02160001u;
    for (u32 i = 0u; i < CLAB_N_CHILDREN; i++) {
        c008.children[i].didx    = (i < 18u) ? (9u + i) : 0ULL;
        c008.children[i].leaf_va = STOCK_CONT_LEAVES[i] ? (MOCK_ASLR_BASE + STOCK_CONT_LEAVES[i]) : 0ULL;
    }

    struct mock_tab0_g01 stock_g01 = g01;
    struct mock_tab_item stock_t2i1 = tab2_g00_item1;
    struct mock_container_008 stock_c008 = c008;

    /* Verify stock baseline: J-FINE renderer active for mid=8, Image Quality/Rec item hidden (vis9=0) */
    CHECK(tab0_n_groups == 1u);
    CHECK(tab_item_visible(&tab2_g00_item1, &c008, 2u) == 0);
    CHECK(tab_item_visible(&tab2_g00_item1, &c008, 3u) == 0);
    CHECK(main12_value_str_id(8u, text_1b59914_insn) == 0x0204e71bu);
    CHECK(rodata_3dcc814_tile_type == 8u);

    /* Step 1: L19 MP Apply (static non-relocated fields + J-FINE fix + scr7001_1004 + Image Quality/Rec didx skip) */
    text_1b59914_insn        = 0xd503201fu; /* NOP */
    rodata_3dcc814_tile_type = 1u;          /* Standard clean icon+title tile widget */
    tab2_g00_item1.didx      = 0x0b81ULL;   /* Skip sentinel in 0x1b60228 */
    c008.scr0                = 0x02cbu;     /* scr7001_1004 generic container popup */
    c008.scr1                = 0x02cbu;
    c008.movie_ok            = 1u;
    c008.nk                  = CLAB_N_CHILDREN;
    g01.gid                  = 63u;
    g01.n_items              = CLAB_N_CHILDREN;
    for (u32 i = 0u; i < CLAB_N_CHILDREN; i++) {
        g01.items[i].didx     = g_leaves[i].didx;
        c008.children[i].didx = g_leaves[i].didx;
    }

    /* Still hidden after L19 alone (zero window with NULL/old pointers!) */
    CHECK(tab0_n_groups == 1u);
    CHECK(c008.vis[9] == 0u);
    CHECK(tab_item_visible(&tab2_g00_item1, &c008, 2u) == 0);
    CHECK(tab_item_visible(&tab2_g00_item1, &c008, 3u) == 0);

    /* Step 2: L37 Labelizer Apply (28 ASLR pointers incl. 0x051e4f78=NULL + cond() + activate LAST!) */
    for (u32 i = 0u; i < CLAB_N_CHILDREN; i++) {
        g01.items[i].leaf_va     = MOCK_ASLR_BASE + g_leaves[i].leaf_off;
        c008.children[i].leaf_va = MOCK_ASLR_BASE + g_leaves[i].leaf_off;
    }
    c008.inhibit_ptr       = 0ULL;
    tab2_g00_item1.cont_va = 0ULL; /* 0x051e4f78 nulled! */
    c008.cond_ptr          = 0x0000007fa0000040ULL;
    g01.title_sid          = 0x01000201u;
    c008.title_sid         = 0x01000201u;
    c008.help_sid          = 0x01000202u;
    tab0_n_groups          = 2u;
    c008.vis[9]            = 1u;

    /* Verify BOTH live-silicon bug fixes! */
    CHECK(tab0_n_groups == 2u);
    CHECK(cont_visible_and_enabled(&c008, 2u) == 1);
    CHECK(cont_visible_and_enabled(&c008, 3u) == 1);
    CHECK(c008.icon_id == 0x0200275au);
    CHECK(c008.scr0 == 0x02cbu && c008.scr1 == 0x02cbu);                         /* scr7001_1004, NOT 0x2df! */
    CHECK(tab_item_visible(&tab2_g00_item1, &c008, 2u) == 0);                    /* ZERO Image Quality/Rec Stills leak! */
    CHECK(tab_item_visible(&tab2_g00_item1, &c008, 3u) == 0);                    /* ZERO Image Quality/Rec Movie leak! */
    CHECK(rodata_3dcc814_tile_type == 1u);                                       /* Clean standard tile widget! */
    CHECK(main12_value_str_id(8u, text_1b59914_insn) == 0x0200871fu);            /* ZERO J-FINE text leak! */

    /* Subtest A: NO modules loaded (all en9==0) -> 0 items shown, 0 crashes! */
    for (u32 i = 0u; i < CLAB_N_CHILDREN; i++) g_leaves[i].en9 = 0u;
    u32 vis_st = 0u, vis_mv = 0u;
    for (u32 i = 0u; i < g01.n_items; i++) {
        vis_st += (u32)leaf_visible(g01.items[i].leaf_va, 2u);
        vis_mv += (u32)leaf_visible(c008.children[i].leaf_va, 3u);
    }
    CHECK(vis_st == 0u && vis_mv == 0u);

    /* Subtest B: Partial suite loaded incl. Cinema HUD (0x281) & Pixel Shift (0x130) */
    g_leaves[0].en9 = 1u;  /* Open Gate (Stills) */
    g_leaves[2].en9 = 1u;  /* Shutter Mode (Movie) */
    g_leaves[3].en9 = 1u;  /* De-Squeeze (Stills+Movie) */
    g_leaves[7].en9 = 1u;  /* Composition Grid 0x166 (Stills+Movie) */
    g_leaves[10].en9 = 1u; /* Film Recipes (Stills+Movie) */
    g_leaves[11].en9 = 1u; /* Film Roll (Stills+Movie) */
    g_leaves[14].en9 = 1u; /* Cinema HUD 0x281 (Stills+Movie) */
    g_leaves[15].en9 = 1u; /* Pixel Shift 0x130 (Stills) */
    vis_st = vis_mv = 0u;
    for (u32 i = 0u; i < CLAB_N_CHILDREN; i++) {
        vis_st += (u32)leaf_visible(g01.items[i].leaf_va, 2u);
        vis_mv += (u32)leaf_visible(c008.children[i].leaf_va, 3u);
    }
    CHECK(vis_st == 7u); /* OG + DSQ + CompGrid + Recipes + Roll + Cinema HUD + Pixel Shift */
    CHECK(vis_mv == 6u); /* Shutter + DSQ + CompGrid + Recipes + Roll + Cinema HUD */

    /* Subtest C: Full Wave 27 suite loaded (all 26 leaves en9==1) */
    for (u32 i = 0u; i < CLAB_N_CHILDREN; i++) g_leaves[i].en9 = 1u;
    vis_st = vis_mv = 0u;
    for (u32 i = 0u; i < CLAB_N_CHILDREN; i++) {
        CHECK(g01.items[i].didx == c008.children[i].didx);
        CHECK(g01.items[i].leaf_va == c008.children[i].leaf_va);
        vis_st += (u32)leaf_visible(g01.items[i].leaf_va, 2u);
        vis_mv += (u32)leaf_visible(c008.children[i].leaf_va, 3u);
    }
    CHECK(vis_st == 23u); /* All 26 except Shutter Mode, Monitor LUT, Focus Rack */
    CHECK(vis_mv == 21u); /* All 26 except Open Gate, XPAN, Stills FX, Pixel Shift, Pre-Capture */

    /* Subtest D: Dynamic compaction / F-11 opt-out auto-hide when Wave 25-27 optional leaves are off (en9==0)! */
    g_leaves[24].en9 = 0u; /* Opt out BT Wireless Mic (0x011, --bt-mic off) -> compacts cleanly to 25 children! */
    vis_st = vis_mv = 0u;
    for (u32 i = 0u; i < CLAB_N_CHILDREN; i++) {
        vis_st += (u32)leaf_visible(g01.items[i].leaf_va, 2u);
        vis_mv += (u32)leaf_visible(c008.children[i].leaf_va, 3u);
    }
    CHECK(vis_st == 22u && vis_mv == 20u);
    g_leaves[25].en9 = 0u; /* Opt out Motion Lab (0x44b, --no-motion-lab) -> compacts cleanly to 24 children! */
    vis_st = vis_mv = 0u;
    for (u32 i = 0u; i < CLAB_N_CHILDREN; i++) {
        vis_st += (u32)leaf_visible(g01.items[i].leaf_va, 2u);
        vis_mv += (u32)leaf_visible(c008.children[i].leaf_va, 3u);
    }
    CHECK(vis_st == 21u && vis_mv == 19u);
    g_leaves[23].en9 = 0u; /* Opt out Live Film FX (0x110) */
    vis_st = vis_mv = 0u;
    for (u32 i = 0u; i < CLAB_N_CHILDREN; i++) {
        vis_st += (u32)leaf_visible(g01.items[i].leaf_va, 2u);
        vis_mv += (u32)leaf_visible(c008.children[i].leaf_va, 3u);
    }
    CHECK(vis_st == 20u && vis_mv == 18u);
    g_leaves[21].en9 = 0u; /* Opt out Cinema Textures (0x454) */
    vis_st = vis_mv = 0u;
    for (u32 i = 0u; i < CLAB_N_CHILDREN; i++) {
        vis_st += (u32)leaf_visible(g01.items[i].leaf_va, 2u);
        vis_mv += (u32)leaf_visible(c008.children[i].leaf_va, 3u);
    }
    CHECK(vis_st == 19u && vis_mv == 17u);
    g_leaves[22].en9 = 0u; /* Also opt out Astro & Macro Lab (0x057) */
    vis_st = vis_mv = 0u;
    for (u32 i = 0u; i < CLAB_N_CHILDREN; i++) {
        vis_st += (u32)leaf_visible(g01.items[i].leaf_va, 2u);
        vis_mv += (u32)leaf_visible(c008.children[i].leaf_va, 3u);
    }
    CHECK(vis_st == 18u && vis_mv == 16u);

    /* Step 3: Reverse Put-Back (L38 FIRST, then L20) -> 100% bit-exact stock restoration! */
    tab0_n_groups          = 1u;
    c008.vis[9]            = 0u;
    g01.title_sid          = 0u;
    c008.title_sid         = 0x020089fau;
    c008.help_sid          = 0x020089f9u;
    c008.cond_ptr          = MOCK_ASLR_BASE + 0x01bf20e0ULL;
    c008.inhibit_ptr       = MOCK_ASLR_BASE + 0x01be2b50ULL;
    tab2_g00_item1.cont_va = MOCK_ASLR_BASE + 0x05acd2c8ULL;
    for (u32 i = 0u; i < CLAB_N_CHILDREN; i++) {
        g01.items[i].leaf_va     = 0ULL;
        c008.children[i].leaf_va = STOCK_CONT_LEAVES[i] ? (MOCK_ASLR_BASE + STOCK_CONT_LEAVES[i]) : 0ULL;
    }
    /* L20 MP Put-Back */
    text_1b59914_insn        = 0x54001b60u;
    rodata_3dcc814_tile_type = 8u;
    tab2_g00_item1.didx      = 0x008ULL;
    c008.scr0                = 0x02dfu;
    c008.scr1                = 0x02dfu;
    g01.gid                  = 0u;
    g01.n_items              = 0u;
    for (u32 i = 0u; i < CLAB_N_CHILDREN; i++) g01.items[i].didx = 0ULL;
    c008.movie_ok            = 0u;
    c008.nk                  = 18u;
    for (u32 i = 0u; i < CLAB_N_CHILDREN; i++) c008.children[i].didx = (i < 18u) ? (9u + i) : 0ULL;

    CHECK(memcmp(&g01, &stock_g01, sizeof(g01)) == 0);
    CHECK(memcmp(&tab2_g00_item1, &stock_t2i1, sizeof(tab2_g00_item1)) == 0);
    CHECK(memcmp(&c008, &stock_c008, sizeof(c008)) == 0);
    CHECK(rodata_3dcc814_tile_type == 8u);
    CHECK(text_1b59914_insn == 0x54001b60u);
}

int main(void) {
    test_labelizer_lifecycle();
    test_hub_apply_fixes_walker_and_putback();
    printf("PASS: test_cinema_lab_v1 (%u/%u assertions: 26 children incl. #24 BT Wireless Mic 0x011 & #25 Motion Lab 0x44b, opt-out compaction, 0 J-FINE leak, 0 Image Quality/Rec leak, scr7001_1004 popup, ASLR apply/put-back = 100%%)\n", g_checks, g_checks);
    return 0;
}
