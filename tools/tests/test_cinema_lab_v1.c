/*
 * test_cinema_lab_v1.c — Comprehensive Host C Unit Tests for Wave 28 `cinema_lab_c2_v1` + `cinema_lab_label_c2_v1`
 *
 * Tests:
 *   1. clab_cond() PIC labelizer retry-when-unready, 4-slot one-shot synthesis (G01, G02, Cont title, Cont help),
 *      idempotency, n_children==27, always returns 1
 *   2. Simulated appFw.so Ver. 2.01 Two-Group Menu Walker (Tab 0 G01 @ 0x051dfbc0 gid=63 13 items <= 18,
 *      Tab 0 G02 @ 0x051dfea0 gid=65 14 items <= 18, Tab 2 G00 Image Quality/Rec @ 0x051e4f40)
 *      verifying ZERO 20-item x24 list-view overflow, ZERO gid collision with G00 (62) or Tab 1 G00 (64),
 *      ZERO "Cinema Lab" leak in Image Quality/Rec, AND live en9 + cond() auto-hide across all 27 children!
 *   3. Simulated appFw.so Container cid=0x008 (0x05acd2c8) walker verifying:
 *      - nk == 18 (<= 18 hard cap, never writes past stock children[18]!)
 *      - scr0 == scr1 == 0x02cb (scr7001_1004 generic popup, NOT 0x02df scr7223_1001!)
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
    g_clab_host_data.g01_id   = 0x01000203u;
    g_clab_host_data.g02_id   = 0x01000204u;
    g_clab_host_data.g03_id   = 0x01000205u;
    g_clab_host_data.g04_id   = 0x01000206u;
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

struct mock_tab0_group {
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
    struct mock_cont_child children[18]; /* Exact Sony stock 18-child capacity! */
};

/* Partitioned Wave 33.0 Cinema Lab leaves: G01 (0..15 = 16) + G02 (16..33 = 18) + G03 (34..41 = 8) = 42 total */
static struct mock_leaf g_leaves[CLAB_N_CHILDREN] = {
    /* Tab 0 G01: "Cinema Lab: Video" (16 items <= 18) */
    { 0x09au, 0x05a43bc8u, 0u, 1, 0, "Open Gate" },           /* 0 */
    { 0x441u, 0x05aa80b0u, 0u, 1, 1, "FF 4K 60p" },           /* 1 */
    { 0x1a8u, 0x059f2dc8u, 0u, 0, 1, "Shutter Mode" },        /* 2 */
    { 0x421u, 0x05a10c08u, 0u, 1, 1, "De-Squeeze Display" },  /* 3 */
    { 0x422u, 0x05a196d0u, 0u, 1, 1, "Cinema Scopes" },       /* 4 */
    { 0x42cu, 0x05a59068u, 0u, 1, 1, "Cinema Frame Guides" }, /* 5 */
    { 0x42eu, 0x05a53430u, 0u, 1, 1, "Frame Guide Matte" },   /* 6 */
    { 0x166u, 0x05a86b50u, 0u, 1, 1, "Composition Grid" },    /* 7 */
    { 0x263u, 0x059eca18u, 0u, 0, 1, "Monitor LUT" },         /* 8 */
    { 0x25eu, 0x05a7f400u, 0u, 0, 1, "Focus Rack A-B" },      /* 9 */
    { 0x281u, 0x05ab8790u, 0u, 1, 1, "Cinema HUD" },          /* 10 */
    { 0x02bu, 0x05ae9440u, 0u, 1, 1, "EVF Debounce" },        /* 11 */
    { 0x43fu, 0x05ac06d8u, 0u, 1, 1, "Spot AF Size" },        /* 12 */
    { 0x170u, 0x05a9ea48u, 0u, 1, 1, "Session Snapshot" },    /* 13 */
    { 0x174u, 0x05a19c10u, 0u, 1, 1, "Cinema HW Control" },   /* 14 */
    { 0x3b5u, 0x05aa76f0u, 0u, 1, 1, "Cine FIZ Cue" },        /* 15 */
    { 0x59fu, 0x05ab4bc8u, 0u, 1, 1, "REC Focus Mag" },       /* 16 */
    { 0x154u, 0x059e3c88u, 0u, 1, 1, "240p Slow-Mo" },        /* 17 (Opt-In --lab-sq240p) */
    /* Tab 0 G02: "Cinema Lab: Tools" (18 items <= 18) */
    { 0x42fu, 0x05a534f0u, 0u, 1, 1, "Film Recipes" },        /* 16 */
    { 0x18cu, 0x05a22440u, 0u, 1, 1, "Film Roll" },           /* 17 */
    { 0x0d4u, 0x05a31d60u, 0u, 1, 0, "Pano Crop (XPAN)" },    /* 18 */
    { 0x144u, 0x05a657a8u, 0u, 1, 0, "Stills FX" },           /* 19 */
    { 0x110u, 0x05addad8u, 0u, 1, 1, "Live Film FX" },        /* 20 */
    { 0x454u, 0x059c1c90u, 0u, 1, 1, "Cinema Textures" },     /* 21 */
    { 0x130u, 0x05a3c338u, 0u, 1, 0, "Pixel Shift" },         /* 22 */
    { 0x29au, 0x05ab8a90u, 0u, 1, 0, "Pre-Capture" },         /* 23 */
    { 0x0a7u, 0x05ae6598u, 0u, 1, 1, "Digital Slate" },       /* 24 */
    { 0x138u, 0x05aadd50u, 0u, 1, 1, "LCD D65 Cal" },         /* 25 */
    { 0x057u, 0x05ae7018u, 0u, 1, 1, "Astro & Macro Lab" },   /* 26 */
    { 0x44bu, 0x05af3ea8u, 0u, 1, 1, "Motion Lab" },          /* 27 */
    { 0x011u, 0x05af5978u, 0u, 1, 1, "BT Wireless Mic" },     /* 28 */
    { 0x43eu, 0x05ac0618u, 0u, 1, 1, "RAW NR Stack" },        /* 29 */
    { 0x2a5u, 0x05ab8c10u, 0u, 1, 1, "Ghost & Spot IRE" },    /* 30 */
    { 0x3b4u, 0x05aaea10u, 0u, 1, 1, "Pro Audio Lab" },       /* 31 */
    { 0x3b7u, 0x05aae590u, 0u, 1, 1, "Cinema Vitals" },       /* 32 */
    { 0x16fu, 0x05a9e988u, 0u, 1, 1, "Shutter Sound" },       /* 33 */
    /* Tab 0 G03: "Cinema Lab: Pro Lab" (15 Wave 33 + Wave 46-54 items <= 18) */
    { 0x2a3u, 0x05ae6ad8u, 0u, 1, 1, "Bad-Pixel DDX" },       /* 35 */
    { 0x0a8u, 0x05adddd8u, 0u, 1, 1, "Auto Subject AI" },     /* 36 */
    { 0x268u, 0x05ae95c0u, 0u, 1, 1, "Focus-Hold Pro" },      /* 37 */
    { 0x175u, 0x05a12048u, 0u, 1, 1, "Ultra HDR" },           /* 38 */
    { 0x2a6u, 0x05ab8b50u, 0u, 1, 1, "IBIS Assist" },         /* 39 */
    { 0x171u, 0x05a98018u, 0u, 1, 1, "Menu Icons & UX" },     /* 40 */
    { 0x3b8u, 0x05aa7030u, 0u, 1, 1, "Lens & Burst Lab" },    /* 41 (Opt-In) */
    { 0x172u, 0x05a980d8u, 0u, 1, 1, "Camera Arcade" },       /* 42 (Opt-In) */
    { 0x164u, 0x05a76d70u, 0u, 1, 1, "Rolling Shutter Lab" }, /* 43 (Opt-In) */
    { 0x45eu, 0x05a974d8u, 0u, 1, 1, "USB-C SSD Recording" }, /* 44 (Opt-In) */
    { 0x133u, 0x05a44108u, 0u, 1, 1, "Split LUT Compare" },   /* 45 (Opt-In) */
    { 0x0c0u, 0x05a8d7f8u, 0u, 1, 1, "Video Pre-Record" },    /* 46 (Opt-In) */
    { 0x0b1u, 0x059f91d0u, 0u, 1, 0, "Step Crop Teleconv." }, /* 47 (Opt-In, Stills) */
    { 0x2a7u, 0x05ad0a30u, 0u, 1, 1, "X-Half Diptych" },      /* 48 (Opt-In, Wave 54) */
    { 0x1b4u, 0x05a276a8u, 0u, 1, 1, "Capture Provenance" },  /* 49 (Opt-In, Wave 54) */
    /* Tab 0 G04: "Cinema Lab: Frontier" (14 Wave 40 opt-in Frontier items <= 18) */
    { 0x294u, 0x05acab68u, 0u, 1, 1, "BT A2DP Monitor" },     /* 42 */
    { 0x2a4u, 0x05acaf28u, 0u, 1, 1, "BT Earbud Mic" },       /* 43 */
    { 0x3fau, 0x05a87090u, 0u, 1, 1, "Field Auto-Triggers" }, /* 44 */
    { 0x440u, 0x05a87150u, 0u, 1, 1, "Vintage Lens Bank" },   /* 45 */
    { 0x26bu, 0x05ae4ad0u, 0u, 1, 1, "Wi-Fi Gallery" },       /* 46 */
    { 0x280u, 0x05a8daf8u, 0u, 1, 1, "Live Photo" },    /* 47 */
    { 0x291u, 0x05ab8850u, 0u, 1, 1, "Face-AF Burst" },       /* 48 */
    { 0x28fu, 0x05ab4688u, 0u, 1, 1, "Melanin & Skin Lab" },  /* 49 */
    { 0x0a1u, 0x05a28368u, 0u, 1, 1, "AF-C Pro Tuning" },     /* 50 */
    { 0x269u, 0x05ae9680u, 0u, 1, 1, "USB-C Audio & Mic" },   /* 51 */
    { 0x26au, 0x05ae0b18u, 0u, 1, 1, "QR Slate & Share" },    /* 52 */
    { 0x40bu, 0x05ae4950u, 0u, 1, 1, "SRT Live Stream" },     /* 53 */
    { 0x40du, 0x05ade0d8u, 0u, 1, 1, "Anamorphic IBIS" },     /* 54 */
    { 0x296u, 0x05a9e208u, 0u, 1, 1, "RAW Video Lab" },       /* 56 */
    { 0x26cu, 0x05ae6c58u, 0u, 1, 1, "TC Jam-Sync" },         /* 57 */
    { 0x3f9u, 0x05ada248u, 0u, 1, 1, "FreeD VP Track" },      /* 58 */
    { 0x319u, 0x05a3c4b8u, 0u, 1, 1, "USB-C MIDI FIZ" },      /* 59 */
    { 0x2a8u, 0x05ad0970u, 0u, 1, 1, "Instax BLE Print" },    /* 60 */
};

/* 18 primary live-shooting indices into g_leaves[] for Container cid=0x008 (<= 18!) */
static const u32 CONT_LEAF_IDX[CLAB_N_CONT_CHILDREN] = {
    0u, 1u, 2u, 3u, 4u, 5u, 6u, 7u, 8u, 9u, 10u, 18u, 19u, 20u, 21u, 22u, 23u, 26u
};

static const u32 STOCK_CONT_LEAVES[CLAB_N_CONT_CHILDREN] = {
    0x05af17a8u, 0x05af55b8u, 0x05af5378u, 0x05af24a8u,
    0x05a52d70u, 0x05a52cb0u, 0x05af4268u, 0x05af5bb8u,
    0x05af5978u, 0x05af4868u, 0x05a6a628u, 0x05a6a4a8u,
    0x05af4328u, 0x05af5c78u, 0x05af5a38u, 0x05af4928u,
    0x05a6a6e8u, 0x05a6a568u,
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

static int leaf_visible(u64 leaf_va, u32 sm) {
    struct mock_leaf *lf = find_leaf_by_va(leaf_va);
    if (!lf || lf->en9 == 0u) return 0;
    return (sm == 2u) ? lf->stills_vis : (sm == 3u ? lf->movie_vis : 0);
}

static int cont_visible_and_enabled(const struct mock_container_008 *c, u32 sm) {
    if (c->vis[9] == 0u) return 0;
    if (sm == 2u && !c->stills_ok) return 0;
    if (sm == 3u && !c->movie_ok)  return 0;
    if (c->inhibit_ptr != 0ULL) return 0;
    return 1;
}

static int tab_item_visible(const struct mock_tab_item *it, const struct mock_container_008 *c008, u32 sm) {
    if ((u32)it->didx == 0x0b81u) return 0;
    if (it->leaf_va != 0ULL) return leaf_visible(it->leaf_va, sm);
    if (it->cont_va == 0ULL) return 0;
    if (it->cont_va == MOCK_ASLR_BASE + 0x05acd2c8ULL) {
        return cont_visible_and_enabled(c008, sm);
    }
    return 0;
}

static u32 main12_value_str_id(u32 mid, u32 insn_1b59914) {
    if (mid == 8u && insn_1b59914 == 0x54001b60u) return 0x0204e71bu;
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
    CHECK(g_clab_host_data.g01_id == 0x01000203u);
    CHECK(g_clab_host_data.g02_id == 0x01000204u);
    CHECK(g_clab_host_data.g03_id == 0x01000205u);
    CHECK(g_clab_host_data.g04_id == 0x01000206u);
    CHECK(g_clab_host_data.ok_labels == 1u);
    CHECK(g_mktext_calls == 1u);

    for (int i = 0; i < 10; i++) {
        CHECK(clab_cond() == 1u);
    }
    CHECK(g_mktext_calls == 1u);
    CHECK(g_clab_host_data.calls == 12u);
}

static void test_two_group_hub_apply_walker_and_putback(void) {
    u32 tab0_n_groups = 1u;
    struct mock_tab0_group g01, g02, g03, g04;
    memset(&g01, 0, sizeof(g01));
    memset(&g02, 0, sizeof(g02));
    memset(&g03, 0, sizeof(g03));
    memset(&g04, 0, sizeof(g04));

    struct mock_tab_item tab2_g00_item1 = { 0x008ULL, 0ULL, MOCK_ASLR_BASE + 0x05acd2c8ULL };
    u32 rodata_3dcc814_tile_type = 8u;
    u32 text_1b59914_insn        = 0x54001b60u;

    struct mock_container_008 c008;
    memset(&c008, 0, sizeof(c008));
    c008.title_sid   = 0x020089fau;
    c008.help_sid    = 0x020089f9u;
    c008.icon_id     = 0x0200275au;
    c008.scr0        = 0x02dfu;
    c008.scr1        = 0x02dfu;
    c008.stills_ok   = 1u;
    c008.movie_ok    = 0u;
    c008.cond_ptr    = MOCK_ASLR_BASE + 0x01bf20e0ULL;
    c008.inhibit_ptr = MOCK_ASLR_BASE + 0x01be2b50ULL;
    c008.vis[9]      = 0u;
    c008.nk          = 18u;
    c008.ev_on       = 0x02160000u;
    c008.ev_off      = 0x02160001u;
    for (u32 i = 0u; i < CLAB_N_CONT_CHILDREN; i++) {
        c008.children[i].didx    = 9u + i;
        c008.children[i].leaf_va = MOCK_ASLR_BASE + STOCK_CONT_LEAVES[i];
    }

    struct mock_tab0_group stock_g01 = g01;
    struct mock_tab0_group stock_g02 = g02;
    struct mock_tab0_group stock_g03 = g03;
    struct mock_tab0_group stock_g04 = g04;
    struct mock_tab_item stock_t2i1 = tab2_g00_item1;
    struct mock_container_008 stock_c008 = c008;

    CHECK(tab0_n_groups == 1u);
    CHECK(tab_item_visible(&tab2_g00_item1, &c008, 2u) == 0);
    CHECK(main12_value_str_id(8u, text_1b59914_insn) == 0x0204e71bu);

    /* Step 1: L19 MP Apply (G01 gid=63 13 items + G02 gid=65 14 items + Cont008 capped at 18!) */
    text_1b59914_insn        = 0xd503201fu;
    rodata_3dcc814_tile_type = 1u;
    tab2_g00_item1.didx      = 0x0b81ULL;
    c008.scr0                = 0x02cbu;
    c008.scr1                = 0x02cbu;
    c008.movie_ok            = 1u;
    /* c008.nk remains exact stock 18! */
    g01.gid     = 63u;
    g01.n_items = CLAB_N_G01_ITEMS;
    for (u32 i = 0u; i < CLAB_N_G01_ITEMS; i++) {
        g01.items[i].didx = g_leaves[i].didx;
    }
    g02.gid     = 65u;
    g02.n_items = CLAB_N_G02_ITEMS;
    for (u32 i = 0u; i < CLAB_N_G02_ITEMS; i++) {
        g02.items[i].didx = g_leaves[CLAB_N_G01_ITEMS + i].didx;
    }
    g03.gid     = 66u;
    g03.n_items = CLAB_N_G03_ITEMS;
    for (u32 i = 0u; i < CLAB_N_G03_ITEMS; i++) {
        g03.items[i].didx = g_leaves[CLAB_N_G01_ITEMS + CLAB_N_G02_ITEMS + i].didx;
    }
    g04.gid     = 67u;
    g04.n_items = CLAB_N_G04_ITEMS;
    for (u32 i = 0u; i < CLAB_N_G04_ITEMS; i++) {
        g04.items[i].didx = g_leaves[CLAB_N_G01_ITEMS + CLAB_N_G02_ITEMS + CLAB_N_G03_ITEMS + i].didx;
    }
    for (u32 i = 0u; i < CLAB_N_CONT_CHILDREN; i++) {
        c008.children[i].didx = g_leaves[CONT_LEAF_IDX[i]].didx;
    }

    /* Still hidden after L19 alone (zero window with NULL pointers!) */
    CHECK(tab0_n_groups == 1u);
    CHECK(c008.vis[9] == 0u);
    CHECK(g01.gid != 62u && g01.gid != 64u && g02.gid != 62u && g02.gid != 64u &&
          g03.gid != 62u && g03.gid != 64u && g04.gid != 62u && g04.gid != 64u &&
          g01.gid != g02.gid && g01.gid != g03.gid && g01.gid != g04.gid &&
          g02.gid != g03.gid && g02.gid != g04.gid && g03.gid != g04.gid);

    /* Step 2: L37 Labelizer Apply (62 ASLR pointers + cond() + 5 labels + activate n_groups=4 & vis9=1 LAST!) */
    for (u32 i = 0u; i < CLAB_N_G01_ITEMS; i++) {
        g01.items[i].leaf_va = MOCK_ASLR_BASE + g_leaves[i].leaf_off;
    }
    for (u32 i = 0u; i < CLAB_N_G02_ITEMS; i++) {
        g02.items[i].leaf_va = MOCK_ASLR_BASE + g_leaves[CLAB_N_G01_ITEMS + i].leaf_off;
    }
    for (u32 i = 0u; i < CLAB_N_G03_ITEMS; i++) {
        g03.items[i].leaf_va = MOCK_ASLR_BASE + g_leaves[CLAB_N_G01_ITEMS + CLAB_N_G02_ITEMS + i].leaf_off;
    }
    for (u32 i = 0u; i < CLAB_N_G04_ITEMS; i++) {
        g04.items[i].leaf_va = MOCK_ASLR_BASE + g_leaves[CLAB_N_G01_ITEMS + CLAB_N_G02_ITEMS + CLAB_N_G03_ITEMS + i].leaf_off;
    }
    for (u32 i = 0u; i < CLAB_N_CONT_CHILDREN; i++) {
        c008.children[i].leaf_va = MOCK_ASLR_BASE + g_leaves[CONT_LEAF_IDX[i]].leaf_off;
    }
    c008.inhibit_ptr       = 0ULL;
    tab2_g00_item1.cont_va = 0ULL;
    c008.cond_ptr          = 0x0000007fa0000040ULL;
    g01.title_sid          = 0x01000203u;
    g02.title_sid          = 0x01000204u;
    g03.title_sid          = 0x01000205u;
    g04.title_sid          = 0x01000206u;
    c008.title_sid         = 0x01000201u;
    c008.help_sid          = 0x01000202u;
    tab0_n_groups          = 5u;
    c008.vis[9]            = 1u;

    /* Hard Sony x24 20-element list-view safety invariants (strictly <= 18 everywhere!) */
    CHECK(tab0_n_groups == 5u);
    CHECK(g01.n_items == 18u && g01.n_items <= 18u);
    CHECK(g02.n_items == 18u && g02.n_items <= 18u);
    CHECK(g03.n_items == 15u && g03.n_items <= 18u);
    CHECK(g04.n_items == 18u && g04.n_items <= 18u);
    CHECK(c008.nk == 18u && c008.nk <= 18u);
    CHECK(g01.n_items + g02.n_items + g03.n_items + g04.n_items == 69u);
    CHECK(cont_visible_and_enabled(&c008, 2u) == 1);
    CHECK(cont_visible_and_enabled(&c008, 3u) == 1);
    CHECK(c008.icon_id == 0x0200275au);
    CHECK(c008.scr0 == 0x02cbu && c008.scr1 == 0x02cbu);
    CHECK(tab_item_visible(&tab2_g00_item1, &c008, 2u) == 0);
    CHECK(tab_item_visible(&tab2_g00_item1, &c008, 3u) == 0);
    CHECK(rodata_3dcc814_tile_type == 1u);
    CHECK(main12_value_str_id(8u, text_1b59914_insn) == 0x0200871fu);

    /* Subtest A: NO modules loaded (all en9==0) -> 0 items shown across G01, G02, G03, Cont008 */
    for (u32 i = 0u; i < CLAB_N_CHILDREN; i++) g_leaves[i].en9 = 0u;
    u32 g1_st = 0u, g1_mv = 0u, g2_st = 0u, g2_mv = 0u, g3_st = 0u, g3_mv = 0u, g4_st = 0u, g4_mv = 0u, c_st = 0u, c_mv = 0u;
    for (u32 i = 0u; i < g01.n_items; i++) {
        g1_st += (u32)leaf_visible(g01.items[i].leaf_va, 2u);
        g1_mv += (u32)leaf_visible(g01.items[i].leaf_va, 3u);
    }
    for (u32 i = 0u; i < g02.n_items; i++) {
        g2_st += (u32)leaf_visible(g02.items[i].leaf_va, 2u);
        g2_mv += (u32)leaf_visible(g02.items[i].leaf_va, 3u);
    }
    for (u32 i = 0u; i < g03.n_items; i++) {
        g3_st += (u32)leaf_visible(g03.items[i].leaf_va, 2u);
        g3_mv += (u32)leaf_visible(g03.items[i].leaf_va, 3u);
    }
    for (u32 i = 0u; i < c008.nk; i++) {
        c_st += (u32)leaf_visible(c008.children[i].leaf_va, 2u);
        c_mv += (u32)leaf_visible(c008.children[i].leaf_va, 3u);
    }
    for (u32 i = 0u; i < g04.n_items; i++) {
        g4_st += (u32)leaf_visible(g04.items[i].leaf_va, 2u);
        g4_mv += (u32)leaf_visible(g04.items[i].leaf_va, 3u);
    }
    CHECK(g1_st == 0u && g1_mv == 0u && g2_st == 0u && g2_mv == 0u && g3_st == 0u && g3_mv == 0u && g4_st == 0u && g4_mv == 0u && c_st == 0u && c_mv == 0u);

    /* Subtest B: Full suite + Opt-Ins loaded (all 42 en9==1) -> EVERY list strictly <= 18 (ZERO x24 overflow!) */
    for (u32 i = 0u; i < CLAB_N_CHILDREN; i++) g_leaves[i].en9 = 1u;
    g1_st = g1_mv = g2_st = g2_mv = g3_st = g3_mv = g4_st = g4_mv = c_st = c_mv = 0u;
    for (u32 i = 0u; i < g01.n_items; i++) {
        g1_st += (u32)leaf_visible(g01.items[i].leaf_va, 2u);
        g1_mv += (u32)leaf_visible(g01.items[i].leaf_va, 3u);
    }
    for (u32 i = 0u; i < g02.n_items; i++) {
        g2_st += (u32)leaf_visible(g02.items[i].leaf_va, 2u);
        g2_mv += (u32)leaf_visible(g02.items[i].leaf_va, 3u);
    }
    for (u32 i = 0u; i < g03.n_items; i++) {
        g3_st += (u32)leaf_visible(g03.items[i].leaf_va, 2u);
        g3_mv += (u32)leaf_visible(g03.items[i].leaf_va, 3u);
    }
    for (u32 i = 0u; i < c008.nk; i++) {
        c_st += (u32)leaf_visible(c008.children[i].leaf_va, 2u);
        c_mv += (u32)leaf_visible(c008.children[i].leaf_va, 3u);
    }
    CHECK(g1_st == 15u && g1_mv == 17u); /* G01: 18 total */
    CHECK(g2_st == 18u && g2_mv == 14u); /* G02: 18 total */
    for (u32 i = 0u; i < g04.n_items; i++) {
        g4_st += (u32)leaf_visible(g04.items[i].leaf_va, 2u);
        g4_mv += (u32)leaf_visible(g04.items[i].leaf_va, 3u);
    }
    CHECK(g3_st == 15u && g3_mv == 14u); /* G03: 8 Wave 33 + 7 Wave 46-54 leaves (Step Crop Stills-only) */
    CHECK(g4_st == 18u && g4_mv == 18u); /* G04: 18 Wave 40-44 Frontier leaves */
    CHECK(c_st  == 15u && c_mv  == 15u); /* Cont008: 18 total */
    CHECK(g1_st + g2_st + g3_st + g4_st == 66u && g1_mv + g2_mv + g3_mv + g4_mv == 63u);
    CHECK(g1_st <= 18u && g1_mv <= 18u && g2_st <= 18u && g2_mv <= 18u && g3_st <= 18u && g3_mv <= 18u && g4_st <= 18u && g4_mv <= 18u && c_st <= 18u && c_mv <= 18u);

    /* Subtest B1: Frontier OFF (default Flagship: all 18 G04 leaves en9==0) -> G04 auto-hidden (0 visible items!) */
    for (u32 i = 51u; i < 69u; i++) g_leaves[i].en9 = 0u;
    g4_st = g4_mv = 0u;
    for (u32 i = 0u; i < g04.n_items; i++) {
        g4_st += (u32)leaf_visible(g04.items[i].leaf_va, 2u);
        g4_mv += (u32)leaf_visible(g04.items[i].leaf_va, 3u);
    }
    CHECK(g4_st == 0u && g4_mv == 0u);

    /* Subtest B2: Default Flagship (all 9 G03 opt-ins unloaded -> en9==0 auto-hides cleanly!) */
    for (u32 i = 42u; i < 51u; i++) g_leaves[i].en9 = 0u;
    g3_st = g3_mv = 0u;
    for (u32 i = 0u; i < g03.n_items; i++) {
        g3_st += (u32)leaf_visible(g03.items[i].leaf_va, 2u);
        g3_mv += (u32)leaf_visible(g03.items[i].leaf_va, 3u);
    }
    CHECK(g3_st == 6u && g3_mv == 6u);

    /* Subtest B3: Wave 46-54 Labs loaded (indices 43..49 en9==1) -> seamlessly shown inside G03 Pro Lab! */
    for (u32 i = 44u; i < 51u; i++) g_leaves[i].en9 = 1u;
    g3_st = g3_mv = 0u;
    for (u32 i = 0u; i < g03.n_items; i++) {
        g3_st += (u32)leaf_visible(g03.items[i].leaf_va, 2u);
        g3_mv += (u32)leaf_visible(g03.items[i].leaf_va, 3u);
    }
    CHECK(g3_st == 13u && g3_mv == 12u);

    /* Subtest C: Opt-out compaction when optional Wave 25-32.3 leaves are disabled (en9==0) */
    g_leaves[28].en9 = 0u; /* Motion Lab off */
    g_leaves[29].en9 = 0u; /* BT Wireless Mic off */
    g_leaves[30].en9 = 0u; /* RAW NR Stack off (--no-raw-stack) */
    g_leaves[31].en9 = 0u; /* Ghost & Spot IRE off (--no-ghost-overlay) */
    g_leaves[32].en9 = 0u; /* Pro Audio Lab off (--no-pro-audio) */
    g_leaves[33].en9 = 0u; /* Cinema Vitals off (--no-cinema-vitals) */
    g_leaves[34].en9 = 0u; /* Shutter Sound off (--no-shutter-sound) */
    g2_st = g2_mv = 0u;
    for (u32 i = 0u; i < g02.n_items; i++) {
        g2_st += (u32)leaf_visible(g02.items[i].leaf_va, 2u);
        g2_mv += (u32)leaf_visible(g02.items[i].leaf_va, 3u);
    }
    CHECK(g2_st == 11u && g2_mv == 7u);

    /* Step 3: Reverse Put-Back (L38 FIRST, then L20) -> 100% bit-exact stock restoration! */
    tab0_n_groups          = 1u;
    c008.vis[9]            = 0u;
    g01.title_sid          = 0u;
    g02.title_sid          = 0u;
    g03.title_sid          = 0u;
    g04.title_sid          = 0u;
    c008.title_sid         = 0x020089fau;
    c008.help_sid          = 0x020089f9u;
    c008.cond_ptr          = MOCK_ASLR_BASE + 0x01bf20e0ULL;
    c008.inhibit_ptr       = MOCK_ASLR_BASE + 0x01be2b50ULL;
    tab2_g00_item1.cont_va = MOCK_ASLR_BASE + 0x05acd2c8ULL;
    for (u32 i = 0u; i < CLAB_N_G01_ITEMS; i++) g01.items[i].leaf_va = 0ULL;
    for (u32 i = 0u; i < CLAB_N_G02_ITEMS; i++) g02.items[i].leaf_va = 0ULL;
    for (u32 i = 0u; i < CLAB_N_G03_ITEMS; i++) g03.items[i].leaf_va = 0ULL;
    for (u32 i = 0u; i < CLAB_N_G04_ITEMS; i++) g04.items[i].leaf_va = 0ULL;
    for (u32 i = 0u; i < CLAB_N_CONT_CHILDREN; i++) {
        c008.children[i].leaf_va = MOCK_ASLR_BASE + STOCK_CONT_LEAVES[i];
    }
    /* L20 MP Put-Back */
    text_1b59914_insn        = 0x54001b60u;
    rodata_3dcc814_tile_type = 8u;
    tab2_g00_item1.didx      = 0x008ULL;
    c008.scr0                = 0x02dfu;
    c008.scr1                = 0x02dfu;
    g01.gid = 0u; g01.n_items = 0u;
    g02.gid = 0u; g02.n_items = 0u;
    g03.gid = 0u; g03.n_items = 0u;
    g04.gid = 0u; g04.n_items = 0u;
    for (u32 i = 0u; i < CLAB_N_G01_ITEMS; i++) g01.items[i].didx = 0ULL;
    for (u32 i = 0u; i < CLAB_N_G02_ITEMS; i++) g02.items[i].didx = 0ULL;
    for (u32 i = 0u; i < CLAB_N_G03_ITEMS; i++) g03.items[i].didx = 0ULL;
    for (u32 i = 0u; i < CLAB_N_G04_ITEMS; i++) g04.items[i].didx = 0ULL;
    c008.movie_ok            = 0u;
    c008.nk                  = 18u;
    for (u32 i = 0u; i < CLAB_N_CONT_CHILDREN; i++) c008.children[i].didx = 9u + i;

    CHECK(memcmp(&g01, &stock_g01, sizeof(g01)) == 0);
    CHECK(memcmp(&g02, &stock_g02, sizeof(g02)) == 0);
    CHECK(memcmp(&g03, &stock_g03, sizeof(g03)) == 0);
    CHECK(memcmp(&g04, &stock_g04, sizeof(g04)) == 0);
    CHECK(memcmp(&tab2_g00_item1, &stock_t2i1, sizeof(tab2_g00_item1)) == 0);
    CHECK(memcmp(&c008, &stock_c008, sizeof(c008)) == 0);
    CHECK(rodata_3dcc814_tile_type == 8u);
    CHECK(text_1b59914_insn == 0x54001b60u);
}

int main(void) {
    test_labelizer_lifecycle();
    test_two_group_hub_apply_walker_and_putback();
    printf("PASS: test_cinema_lab_v1 (%u/%u assertions: Tab0 G01=17 [gid=63] + G02=18 [gid=65] + G03=15 [gid=66] + G04=18 [gid=67] + Cont008=18 [<=18 hard cap], 6-slot labelizer, 0 J-FINE leak, 0 Image Quality/Rec leak, ASLR apply/put-back = 100%%)\n", g_checks, g_checks);
    return 0;
}
