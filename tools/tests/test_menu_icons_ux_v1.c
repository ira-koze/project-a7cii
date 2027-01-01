/*
 * test_menu_icons_ux_v1.c — Host x86_64 & WSL2 QEMU AArch64 Unit + Fuzz + Real-Cave Suite
 *                           for `menu_icons_ux_c2_v1` (Wave 33, ILCE-7CM2 Ver. 2.01)
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>

#define HOST_TEST 1
#include "menu_icons_ux_block.c"
#ifdef UXER_HAS_CAVE_BYTES
#include "menu_icons_ux_cave_bytes.h"
#endif
#if defined(__aarch64__) && defined(__linux__) && defined(UXER_HAS_CAVE_BYTES)
#include <sys/mman.h>
#endif

static uint32_t g_asserts = 0u;
#define CHECK(cond) do { \
    g_asserts++; \
    if (!(cond)) { \
        fprintf(stderr, "FAIL @ line %d: %s\n", __LINE__, #cond); \
        return 1; \
    } \
} while (0)

/* Host mocks */
struct uxer_data g_uxer_host_data;
static u64 g_mock_ms         = 1000ULL;
static u32 g_mock_sm         = 2u;
static u32 g_mock_sid        = 0u;
static u32 g_mock_iso        = 14u; /* ISO 800 (Ver. 2.01 PRM 0x063B enum 14) */
static int g_mock_ipc_ret    = 1;
static u32 g_mock_ipc_calls  = 0u;
static u32 g_mock_ipc_last   = 99u;
static u32 g_mock_disp       = UXER_DISP_ALL_INFO;
static i32 g_mock_roll       = 0;
static i32 g_mock_pitch      = 0;
static u16 g_mock_hist[128];
static u32 g_mock_cl_val     = 4u;  /* VV2 */
static u32 g_mock_cl_inh     = 0u;
static u32 g_mock_film_roll  = 2u;  /* Kodak/Cine 6 */
static u32 g_mock_vitals_lvl = 0u;
static u32 g_mock_rec        = 0u;
static u32 g_mock_scope_mode = 0u;
static u32 g_mock_swipe_mute = 0u;
static u32 g_mock_hud_off    = 0u;
static u32 g_mock_hw_keys    = 0u;
static u32 g_mock_toasts     = 0u;
static u32 g_mock_toast_prio = 99u;
static char g_mock_toast_txt[64];
static u32 g_mock_redraws    = 0u;

/* Wave 42 Command Deck 6-Peer Mocks */
static int g_peer_scope_loaded = 1;
static u32 g_peer_scope_mode   = 0u;
static u32 g_peer_scope_commits = 0u;
static u32 g_peer_scope_last_alias = 0u;

static int g_peer_guide_loaded = 1;
static u32 g_peer_guide_mode   = 0u;
static u32 g_peer_guide_commits = 0u;
static u32 g_peer_guide_last_alias = 0u;

static int g_peer_dsq_loaded   = 1;
static u32 g_peer_dsq_ratio    = 0u;
static u32 g_peer_dsq_commits  = 0u;
static u32 g_peer_dsq_last_alias = 0u;

static int g_peer_film_loaded  = 1;
static u32 g_peer_film_row     = 0u;
static u32 g_peer_film_commits = 0u;
static u32 g_peer_film_last_alias = 0u;

static int g_peer_slate_loaded = 1;
static u32 g_peer_slate_roll   = 2u;
static u32 g_peer_slate_scene  = 5u;
static u32 g_peer_slate_take   = 3u;
static u32 g_peer_slate_auto   = 1u;

static int g_peer_clean_loaded = 1;
static u32 g_peer_clean_clear_ticks = 0u;
static u32 g_peer_clean_writes = 0u;

u64  host_monotonic_ms(void) { return g_mock_ms; }
u32  host_sysmode(void)      { return g_mock_sm; }
u32  host_active_sid(void)   { return g_mock_sid; }
u32  host_iso_idx(void)      { return g_mock_iso; }
int  host_send_iso_ipc(u32 idx) {
    g_mock_ipc_calls++;
    g_mock_ipc_last = idx;
    if (g_mock_ipc_ret) g_mock_iso = idx;
    return g_mock_ipc_ret;
}
u32  host_disp_mode(u32 sm, u32 is_evf) { (void)sm; (void)is_evf; return g_mock_disp; }
void host_imu_roll_pitch(i32 *r, i32 *p) { *r = g_mock_roll; *p = g_mock_pitch; }
int  host_hw_hist128(u16 out[128]) { memcpy(out, g_mock_hist, sizeof(g_mock_hist)); return 1; }
u32  host_creative_look(u32 *out_inh) { *out_inh = g_mock_cl_inh; return g_mock_cl_val; }
u32  host_peer_film_roll(void) { return g_mock_film_roll; }
u32  host_peer_vitals_level(void) { return g_mock_vitals_lvl; }
u32  host_rec_active(void)        { return g_mock_rec; }
u32  host_peer_scope_mode(void)   { return g_mock_scope_mode; }
u32  host_peer_swipe_mute(void)   { return g_mock_swipe_mute; }
u32  host_peer_hud_off(void)      { return g_mock_hud_off; }
u32  host_natv_hw_keys(void)      { return g_mock_hw_keys; }
void host_post_toast(u32 prio, u32 accent, u32 dur_ms, const char *msg) {
    (void)accent; (void)dur_ms;
    g_mock_toasts++;
    g_mock_toast_prio = prio;
    strncpy(g_mock_toast_txt, msg ? msg : "", sizeof(g_mock_toast_txt) - 1u);
    g_mock_toast_txt[sizeof(g_mock_toast_txt) - 1u] = '\0';
}
void host_request_redraw(void) { g_mock_redraws++; }
void host_ensure_labels(void)  { g_uxer_host_data.label = 1u; }

int host_deck_read_scope(u32 *out_mode) {
    if (!g_peer_scope_loaded) return 0;
    *out_mode = g_peer_scope_mode;
    return 1;
}
int host_deck_commit_scope(u32 alias) {
    if (!g_peer_scope_loaded) return 0;
    g_peer_scope_commits++;
    g_peer_scope_last_alias = alias;
    if      (alias == 3166u) g_peer_scope_mode = 0u;
    else if (alias == 3167u) g_peer_scope_mode = 1u;
    else if (alias == 4734u) g_peer_scope_mode = 9u;
    else if (alias == 1542u) g_peer_scope_mode = 4u;
    else if (alias == 4735u) g_peer_scope_mode = 10u;
    else return 0;
    g_mock_scope_mode = g_peer_scope_mode;
    return 1;
}
int host_deck_read_guide(u32 *out_mode) {
    if (!g_peer_guide_loaded) return 0;
    *out_mode = g_peer_guide_mode;
    return 1;
}
int host_deck_commit_guide(u32 alias) {
    if (!g_peer_guide_loaded) return 0;
    g_peer_guide_commits++;
    g_peer_guide_last_alias = alias;
    if      (alias == 3209u) g_peer_guide_mode = 0u;
    else if (alias == 3210u) g_peer_guide_mode = 1u;
    else if (alias == 3213u) g_peer_guide_mode = 4u;
    else if (alias == 3214u) g_peer_guide_mode = 5u;
    else if (alias == 3218u) g_peer_guide_mode = 9u;
    else return 0;
    return 1;
}
int host_deck_read_dsq(u32 *out_ratio) {
    if (!g_peer_dsq_loaded) return 0;
    *out_ratio = g_peer_dsq_ratio;
    return 1;
}
int host_deck_commit_dsq(u32 alias) {
    if (!g_peer_dsq_loaded) return 0;
    g_peer_dsq_commits++;
    g_peer_dsq_last_alias = alias;
    if      (alias == 3163u) g_peer_dsq_ratio = 0u;
    else if (alias == 3164u) g_peer_dsq_ratio = 1u;
    else if (alias == 3165u) g_peer_dsq_ratio = 2u;
    else if (alias == 1550u) g_peer_dsq_ratio = 4u;
    else if (alias == 1549u) g_peer_dsq_ratio = 5u;
    else return 0;
    return 1;
}
int host_deck_read_film(u32 *out_row) {
    if (!g_peer_film_loaded) return 0;
    *out_row = g_peer_film_row;
    return 1;
}
int host_deck_commit_film(u32 alias) {
    if (!g_peer_film_loaded) return 0;
    if (alias < 3244u || alias > 3253u) return 0;
    g_peer_film_commits++;
    g_peer_film_last_alias = alias;
    g_peer_film_row = alias - 3244u;
    /* Mirror real film_recipes_block.c publishing its 3s NATV_SRC_RECIPE strip & corner pill */
    if (g_peer_film_row != 0u) {
        struct natv_card rc;
        natv_zero_card(&rc);
        rc.src_id = NATV_SRC_RECIPE;
        rc.kind   = NATV_KIND_STRIP_BOTTOM;
        rc.accent = NATV_ACCENT_GOLD;
        rc.ttl_ms = 3000u;
        natv_copy_str(rc.title, sizeof(rc.title), "FILM RECIPE");
        (void)natv_publish_card(&g_uxer_host_data.natv, &rc);
        (void)natv_publish_pill(&g_uxer_host_data.natv, NATV_SRC_RECIPE, NATV_ACCENT_GOLD,
                                NATV_PF_SHOW_REC, g_peer_film_row, 9u, "PORTRA 400");
    } else {
        (void)natv_clear_card(&g_uxer_host_data.natv, NATV_SRC_RECIPE);
        (void)natv_clear_pill(&g_uxer_host_data.natv, NATV_SRC_RECIPE);
    }
    return 1;
}
int host_deck_read_slate(u32 *out_roll, u32 *out_scene, u32 *out_take, u32 *out_auto) {
    if (!g_peer_slate_loaded) return 0;
    *out_roll  = g_peer_slate_roll;
    *out_scene = g_peer_slate_scene;
    *out_take  = g_peer_slate_take;
    *out_auto  = g_peer_slate_auto;
    return 1;
}
int host_deck_read_clean(u32 *out_mute) {
    if (!g_peer_clean_loaded) return 0;
    *out_mute = g_mock_swipe_mute ? 1u : 0u;
    return 1;
}
int host_deck_set_clean(u32 mute, u32 clear_ticks) {
    if (!g_peer_clean_loaded) return 0;
    g_mock_swipe_mute        = mute ? 1u : 0u;
    g_peer_clean_clear_ticks = clear_ticks;
    g_peer_clean_writes++;
    return 1;
}

static void reset_env(void) {
    memset(&g_uxer_host_data, 0, sizeof(g_uxer_host_data));
    g_mock_ms         = 1000ULL;
    g_mock_sm         = 2u;
    g_mock_sid        = 0u;
    g_mock_iso        = 14u; /* ISO 800 (Ver. 2.01 PRM 0x063B enum 14) */
    g_mock_ipc_ret    = 1;
    g_mock_ipc_calls  = 0u;
    g_mock_ipc_last   = 99u;
    g_mock_disp       = UXER_DISP_ALL_INFO;
    g_mock_roll       = 0;
    g_mock_pitch      = 0;
    for (u32 i = 0u; i < 128u; i++) {
        g_mock_hist[i] = (u16)(40u + ((i * 19u) % 240u));
    }
    g_mock_cl_val     = 4u;
    g_mock_cl_inh     = 0u;
    g_mock_film_roll  = 2u;
    g_mock_vitals_lvl = 0u;
    g_mock_rec        = 0u;
    g_mock_scope_mode = 0u;
    g_mock_swipe_mute = 0u;
    g_mock_hud_off    = 0u;
    g_mock_hw_keys    = 0u;
    g_mock_toasts     = 0u;
    g_mock_toast_prio = 99u;
    g_mock_toast_txt[0] = '\0';
    g_mock_redraws    = 0u;
    g_peer_scope_loaded = 1; g_peer_scope_mode = 0u; g_peer_scope_commits = 0u; g_peer_scope_last_alias = 0u;
    g_peer_guide_loaded = 1; g_peer_guide_mode = 0u; g_peer_guide_commits = 0u; g_peer_guide_last_alias = 0u;
    g_peer_dsq_loaded   = 1; g_peer_dsq_ratio  = 0u; g_peer_dsq_commits   = 0u; g_peer_dsq_last_alias   = 0u;
    g_peer_film_loaded  = 1; g_peer_film_row   = 0u; g_peer_film_commits  = 0u; g_peer_film_last_alias  = 0u;
    g_peer_slate_loaded = 1; g_peer_slate_roll = 2u; g_peer_slate_scene   = 5u; g_peer_slate_take = 3u; g_peer_slate_auto = 1u;
    g_peer_clean_loaded = 1; g_peer_clean_clear_ticks = 0u; g_peer_clean_writes = 0u;
}

static u32 count_nonzero_u16(const u16 *fb, u32 n) {
    u32 c = 0u;
    for (u32 i = 0u; i < n; i++) if (fb[i] != 0u) c++;
    return c;
}

static u32 count_nonzero_u32(const u32 *fb, u32 n) {
    u32 c = 0u;
    for (u32 i = 0u; i < n; i++) if (fb[i] != 0u) c++;
    return c;
}

#if defined(__aarch64__) && defined(__linux__) && defined(UXER_HAS_CAVE_BYTES)
static u32 g_a64_cave_icon_calls = 0u;
static u32 g_a64_cave_iso_calls  = 0u;
static u32 g_a64_cave_stock_icon_calls = 0u;
static u32 g_a64_cave_stock_iso_calls  = 0u;

static u32 a64_fake_icon_hook(u32 didx) {
    g_a64_cave_icon_calls++;
    return uxer_hook_get_item_icon(didx);
}
static void a64_fake_iso_hook(void *ev_ptr) {
    g_a64_cave_iso_calls++;
    uxer_hook_iso_event(ev_ptr);
}

static int run_real_aarch64_cave_exec_test(void) {
    /* Map a synthetic appFw arena containing cave @ +0x01655C00, stock targets @ +0x01B63900
     * and +0x01791C38, and LEAF_VA+0xA8 @ +0x05A980C0 -> execute real compiled cave ARM64 bytes! */
    const size_t arena_sz = 0x05B00000UL;
    uint8_t *arena = (uint8_t *)mmap(NULL, arena_sz, PROT_READ | PROT_WRITE,
                                     MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0);
    if (arena == MAP_FAILED) return 1;

    uint8_t *blk = (uint8_t *)mmap(NULL, 4096UL, PROT_READ | PROT_WRITE,
                                   MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (blk == MAP_FAILED) { munmap(arena, arena_sz); return 1; }

    /* Build synthetic stock stubs at +0x01B63900 (unwinds stp x29,x30,[sp,#-0x30]! & returns 0x570C0001)
     * and +0x01791C38 (returns 0x1791C380) so we verify exact branch targets! */
    uint32_t stub_icon[4] = {
        0x52800020u, /* movz w0, #0x0001 */
        0x72AAE180u, /* movk w0, #0x570C, lsl #16 -> 0x570C0001 */
        0xA8C37BFDu, /* ldp  x29, x30, [sp], #0x30 */
        0xD65F03C0u  /* ret */
    };
    uint32_t stub_iso[3] = {
        0x52987000u, /* movz w0, #0xC380 */
        0x72A2F220u, /* movk w0, #0x1791, lsl #16 -> 0x1791C380 */
        0xD65F03C0u  /* ret */
    };
    memcpy(arena + UXER_CAVE_VA, UXER_CAVE_BYTES, sizeof(UXER_CAVE_BYTES));
    memcpy(arena + 0x01B63900UL, stub_icon, sizeof(stub_icon));
    memcpy(arena + 0x01791C38UL, stub_iso,  sizeof(stub_iso));

    /* Populate synthetic pb_block header with 2 AArch64 trampolines at +0x100 & +0x140 that
     * branch via literal load to a64_fake_icon_hook & a64_fake_iso_hook */
    struct uxer_hdr *hdr = (struct uxer_hdr *)blk;
    hdr->magic       = UXER_MAGIC;
    hdr->version     = UXER_VERSION;
    hdr->base        = (u64)(uintptr_t)arena;
    hdr->data        = (u64)(uintptr_t)&g_uxer_host_data;
    hdr->e_avail     = 0x40u;
    hdr->e_icon_hook = 0x100u;
    hdr->e_iso_hook  = 0x140u;

    /* +0x100: ldr x16, .+8 ; br x16 ; .quad a64_fake_icon_hook */
    uint32_t j_icon[2] = { 0x58000050u, 0xD61F0200u };
    uint64_t p_icon    = (uint64_t)(uintptr_t)&a64_fake_icon_hook;
    memcpy(blk + 0x100u, j_icon, 8u);
    memcpy(blk + 0x108u, &p_icon, 8u);

    /* +0x140: ldr x16, .+8 ; br x16 ; .quad a64_fake_iso_hook */
    uint32_t j_iso[2]  = { 0x58000050u, 0xD61F0200u };
    uint64_t p_iso     = (uint64_t)(uintptr_t)&a64_fake_iso_hook;
    memcpy(blk + 0x140u, j_iso, 8u);
    memcpy(blk + 0x148u, &p_iso, 8u);

    /* Wire LEAF_VA + 0xA8 (0x05A980C0) -> blk + 0x40 */
    uint64_t avail_ptr = (uint64_t)(uintptr_t)(blk + 0x40u);
    memcpy(arena + 0x05A980C0UL, &avail_ptr, 8u);

    /* Make executable pages PROT_READ|PROT_EXEC */
    if (mprotect(arena + (UXER_CAVE_VA & ~0xFFFUL), 0x1000UL, PROT_READ | PROT_EXEC) != 0 ||
        mprotect(arena + 0x01B63000UL, 0x1000UL, PROT_READ | PROT_EXEC) != 0 ||
        mprotect(arena + 0x01791000UL, 0x1000UL, PROT_READ | PROT_EXEC) != 0 ||
        mprotect(blk, 4096UL, PROT_READ | PROT_EXEC) != 0) {
        munmap(blk, 4096UL);
        munmap(arena, arena_sz);
        return 1;
    }
    __builtin___clear_cache((char *)(arena + UXER_CAVE_VA), (char *)(arena + UXER_CAVE_VA + sizeof(UXER_CAVE_BYTES)));
    __builtin___clear_cache((char *)blk, (char *)(blk + 4096UL));

    typedef u32 (*icon_tramp_fn)(void *, u32);
    typedef u32 (*iso_tramp_fn)(void *, void *);
    icon_tramp_fn fn_icon = (icon_tramp_fn)(uintptr_t)(arena + UXER_TRAMP_ICON_VA);
    iso_tramp_fn  fn_iso  = (iso_tramp_fn)(uintptr_t)(arena + UXER_TRAMP_ISO_VA);

    reset_env();
    /* 1. Default-ON on first open/lookup -> curated Open Gate / Cinema Scopes / Menu Icons & UX / Camera Arcade MIDs active! */
    CHECK(fn_icon((void *)0x1234, 0x009Au) == 0x02003C34u); /* Open Gate (mid=0x009A) */
    CHECK(fn_icon((void *)0x1234, 0x0415u) == 0x020023A3u); /* Cinema Scopes (mid=0x0415 -> Scope Curve, NOT Zebra 0x02000F8D!) */
    CHECK(fn_icon((void *)0x1234, 0x0415u) != 0x02000F8Du);
    CHECK(fn_icon((void *)0x1234, 0x016Eu) == 0x02002607u); /* Menu Icons & UX (mid=0x016E) */
    CHECK(fn_icon((void *)0x1234, 0x016Fu) == 0x0200483Au); /* Camera Arcade (mid=0x016F) */
    CHECK(fn_icon((void *)0x1234, 0x0163u) == 0x0200194Eu); /* Rolling Shutter Lab (mid=0x0163) */
    CHECK(fn_icon((void *)0x1234, 0x0451u) == 0x020048BFu); /* USB-C SSD Recording (mid=0x0451) */
    CHECK(fn_icon((void *)0x1234, 0x0132u) == 0x02003B43u); /* Split LUT Compare (mid=0x0132) */
    CHECK(fn_icon((void *)0x1234, 0x00BFu) == 0x020047BAu); /* Video Pre-Record (mid=0x00BF) */
    CHECK(fn_icon((void *)0x1234, 0x00B0u) == 0x02004AE8u); /* Step Crop Teleconv. (mid=0x00B0) */
    CHECK(fn_icon((void *)0x1234, 0x029Bu) == 0x020046BBu); /* X-Half Diptych (mid=0x029B) */
    CHECK(fn_icon((void *)0x1234, 0x01ABu) == 0x02002F6Au); /* Capture Provenance (mid=0x01AB) */
    /* 1b. Explicit Row 0 Off -> real cave falls straight through to stock stub (0x570C0001) */
    uxer_commit(UXER_ALIASES[0]); /* Off */
    CHECK(fn_icon((void *)0x1234, 0x009Au) == 0x570C0001u);
    /* 2. All UX Pro ON -> real cave returns curated icons by exact Ver. 2.01 MID! */
    uxer_commit(UXER_ALIASES[1]); /* All UX Pro */
    CHECK(fn_icon((void *)0x1234, 0x009Au) == 0x02003C34u);
    CHECK(fn_icon((void *)0x1234, 0x016Eu) == 0x02002607u);
    CHECK(fn_icon((void *)0x1234, 0x016Fu) == 0x0200483Au);
    /* 3. Non-Cinema-Lab stock MIDs (0x01AF, 0x018C, 0x02A3) -> stock stub 0x570C0001! */
    CHECK(fn_icon((void *)0x1234, 0x01AFu) == 0x570C0001u);
    CHECK(fn_icon((void *)0x1234, 0x018Cu) == 0x570C0001u);
    CHECK(fn_icon((void *)0x1234, 0x02A3u) == 0x570C0001u);
    /* 4. Non-ISO event through tramp_iso_event -> fast-path stock stub 0x1791C380, 0 hook calls! */
    u32 ev_other[4] = { 0u, 0u, 0x02160098u, 0u };
    u32 prev_iso_calls = g_a64_cave_iso_calls;
    CHECK(fn_iso((void *)0x5678, ev_other) == 0x1791C380u);
    CHECK(g_a64_cave_iso_calls == prev_iso_calls);
    /* 5. Real 350ms double-tap ISO event (0x0216003E) through real cave! */
    u32 ev_iso1[4] = { 0u, 0u, UXER_EV_ISO_ON, 0u };
    u32 ev_iso2[4] = { 0u, 0u, UXER_EV_ISO_ON, 0u };
    g_mock_ms = 5000ULL;
    CHECK(fn_iso((void *)0x5678, ev_iso1) == 0x1791C380u);
    CHECK(ev_iso1[2] == UXER_EV_ISO_ON); /* Tap 1 passes through cleanly */
    g_mock_ms = 5240ULL; /* +240 ms <= 350 ms */
    CHECK(fn_iso((void *)0x5678, ev_iso2) == 0x1791C380u);
    CHECK(ev_iso2[2] == UXER_EV_NOOP_SENTINEL); /* Tap 2 neutralized! */
    CHECK(g_mock_iso == 0u);                    /* Toggled to AUTO ISO! */
    CHECK(g_a64_cave_iso_calls == prev_iso_calls + 2u);

    /* 6. Real AArch64 cave NATV logical event neutralization (LEFT/CENTER/MENU) & zero regression! */
    {
        struct natv_card c;
        natv_zero_card(&c);
        c.src_id = NATV_SRC_SLATE;
        c.kind   = NATV_KIND_CARD_CENTER;
        c.accent = NATV_ACCENT_GOLD;
        c.flags  = NATV_F_DISMISS_MENU | NATV_F_CAPTURE_CENTER | NATV_F_CAPTURE_LR;
        natv_copy_str(c.title, NATV_TITLE_CAP, "DIGITAL SLATE");
        CHECK(natv_publish_card(&g_uxer_host_data.natv, &c) > 0u);

        u32 ev_l[4] = { 0u, 0u, UXER_EV_TACT_LEFT_ON, 0u };
        u32 ev_c[4] = { 0u, 0u, UXER_EV_TACT_ENTER_ON, 0u };
        u32 ev_m[4] = { 0u, 0u, UXER_EV_TACT_MENU_ON, 0u };
        u32 ev_u[4] = { 0u, 0u, UXER_EV_TACT_UP_ON, 0u };
        CHECK(fn_iso((void *)0x5678, ev_l) == 0x1791C380u);
        CHECK(ev_l[2] == UXER_EV_NOOP_SENTINEL); /* LEFT captured & neutralized! */
        CHECK(fn_iso((void *)0x5678, ev_c) == 0x1791C380u);
        CHECK(ev_c[2] == UXER_EV_NOOP_SENTINEL); /* CENTER captured & neutralized! */
        CHECK(fn_iso((void *)0x5678, ev_u) == 0x1791C380u);
        CHECK(ev_u[2] == UXER_EV_TACT_UP_ON);    /* UP not captured -> untouched! */
        CHECK(fn_iso((void *)0x5678, ev_m) == 0x1791C380u);
        CHECK(ev_m[2] == UXER_EV_NOOP_SENTINEL); /* MENU neutralized & card dismissed! */
        CHECK(g_uxer_host_data.natv.card.seq == 0u);
        CHECK(g_uxer_host_data.natv.action_key == NATV_KEY_MENU);

        /* After card dismissed, non-ISO event skips hook on cave fast-path! */
        u32 calls_after = g_a64_cave_iso_calls;
        u32 ev_l2[4] = { 0u, 0u, UXER_EV_TACT_LEFT_ON, 0u };
        CHECK(fn_iso((void *)0x5678, ev_l2) == 0x1791C380u);
        CHECK(ev_l2[2] == UXER_EV_TACT_LEFT_ON && g_a64_cave_iso_calls == calls_after);

        /* 7. Real AArch64 cave Wave 42 2x C2 (0x02030001) -> Cinema Command Deck + deck_open (+0xB20) routing! */
        g_mock_sm = 3u; g_mock_sid = 0u; g_mock_rec = 0u;
        u32 ev_c2_1[4] = { 0u, 0u, UXER_EV_TACT_DELETE_ON, 0u };
        u32 ev_c2_2[4] = { 0u, 0u, UXER_EV_TACT_DELETE_ON, 0u };
        g_mock_ms = 20000ULL;
        CHECK(fn_iso((void *)0x5678, ev_c2_1) == 0x1791C380u);
        CHECK(ev_c2_1[2] == UXER_EV_TACT_DELETE_ON && g_uxer_host_data.deck_open == 0u);
        g_mock_ms = 20180ULL;
        CHECK(fn_iso((void *)0x5678, ev_c2_2) == 0x1791C380u);
        CHECK(ev_c2_2[2] == UXER_EV_NOOP_SENTINEL && g_uxer_host_data.deck_open == 1u);

        /* While deck_open (+0xB20) == 1, D-pad RIGHT, CENTER, MENU enter hook via cave and neutralize! */
        u32 ev_dr[4] = { 0u, 0u, UXER_EV_TACT_RIGHT_ON, 0u };
        u32 ev_dc[4] = { 0u, 0u, UXER_EV_TACT_ENTER_ON, 0u };
        u32 ev_dm[4] = { 0u, 0u, UXER_EV_TACT_MENU_ON,  0u };
        g_mock_ms = 20350ULL;
        CHECK(fn_iso((void *)0x5678, ev_dr) == 0x1791C380u);
        CHECK(ev_dr[2] == UXER_EV_NOOP_SENTINEL && g_uxer_host_data.deck_sel == 1u);
        g_mock_ms = 20500ULL;
        CHECK(fn_iso((void *)0x5678, ev_dc) == 0x1791C380u);
        CHECK(ev_dc[2] == UXER_EV_NOOP_SENTINEL && g_peer_guide_mode == 1u);
        g_mock_ms = 20650ULL;
        CHECK(fn_iso((void *)0x5678, ev_dm) == 0x1791C380u);
        CHECK(ev_dm[2] == UXER_EV_NOOP_SENTINEL && g_uxer_host_data.deck_open == 0u);

        /* After Deck closes, D-pad skips hook on cave fast-path (0 hook calls)! */
        u32 calls_post_deck = g_a64_cave_iso_calls;
        u32 ev_dr2[4] = { 0u, 0u, UXER_EV_TACT_RIGHT_ON, 0u };
        CHECK(fn_iso((void *)0x5678, ev_dr2) == 0x1791C380u);
        CHECK(ev_dr2[2] == UXER_EV_TACT_RIGHT_ON && g_a64_cave_iso_calls == calls_post_deck);
    }
    (void)g_a64_cave_stock_icon_calls;
    (void)g_a64_cave_stock_iso_calls;

    munmap(blk, 4096UL);
    munmap(arena, arena_sz);
    return 0;
}
#endif

int main(void) {
    /* 1. Default-ON Cinema Lab Icons immediately on open/lookup, plus explicit Off override */
    reset_env();
    CHECK(uxer_avail() == 0u);
    CHECK(uxer_cond()  == 1u);
    CHECK(uxer_get()   == 2u); /* Default-ON Row 2: Cinema Menu Icons */
    CHECK(g_uxer_host_data.feature_mask == UXER_F_ICONS);
    CHECK(uxer_hook_get_item_icon(0x009Au) == 0x02003C34u); /* Active BEFORE any manual commit! */
    CHECK(uxer_hook_get_item_icon(0x016Eu) == 0x02002607u); /* Menu Icons & UX exact Ver. 2.01 MID */
    uxer_set(1u);
    CHECK(uxer_get() == 1u);
    CHECK(uxer_commit(UXER_ALIASES[1]) == 1u); /* All UX Pro */
    CHECK(g_uxer_host_data.feature_mask == UXER_F_ALL);
    CHECK(g_uxer_host_data.dual_mode == UXER_DUAL_AUTO_PAIR);
    CHECK(uxer_get() == 1u);
    CHECK(g_mock_toasts == 1u && g_mock_toast_prio == UX_PRIO_ACTION && g_mock_redraws == 1u);

    /* 2. Bespoke Cinema Lab Icon Mapper (all 50 curated 70x60 icons keyed by exact Ver. 2.01 MID!) */
    CHECK(UXER_N_ICON_ENTRIES == 50u);
    CHECK(uxer_hook_get_item_icon(0x0415u) == 0x020023A3u); /* Cinema Scopes (didx=0x0422 -> mid=0x0415: Scope Curve) */
    CHECK(uxer_hook_get_item_icon(0x0415u) != 0x02000F8Du); /* Never Zebra 3-diagonal-lines box! */
    CHECK(uxer_hook_get_item_icon(0x0297u) == 0x02002F80u); /* Bad-Pixel DDX (didx=0x02A3 -> mid=0x0297) */
    CHECK(uxer_hook_get_item_icon(0x016Fu) == 0x0200483Au); /* Camera Arcade (didx=0x0172 -> mid=0x016F) */
    CHECK(uxer_hook_get_item_icon(0x0163u) == 0x0200194Eu); /* Rolling Shutter Lab (didx=0x0164 -> mid=0x0163) */
    CHECK(uxer_hook_get_item_icon(0x0451u) == 0x020048BFu); /* USB-C SSD Recording (didx=0x045E -> mid=0x0451) */
    CHECK(uxer_hook_get_item_icon(0x0132u) == 0x02003B43u); /* Split LUT Compare (didx=0x0133 -> mid=0x0132) */
    CHECK(uxer_hook_get_item_icon(0x00BFu) == 0x020047BAu); /* Video Pre-Record (didx=0x00C0 -> mid=0x00BF) */
    CHECK(uxer_hook_get_item_icon(0x00B0u) == 0x02004AE8u); /* Step Crop Teleconv. (didx=0x00B1 -> mid=0x00B0) */
    CHECK(uxer_hook_get_item_icon(0x029Bu) == 0x020046BBu); /* X-Half Diptych (didx=0x02A7 -> mid=0x029B) */
    CHECK(uxer_hook_get_item_icon(0x01ABu) == 0x02002F6Au); /* Capture Provenance (didx=0x01B4 -> mid=0x01AB) */
    for (u32 i = 0u; i < UXER_N_ICON_ENTRIES; i++) {
        u32 m = k_uxer_cinema_icons[i].mid;
        u32 exp = k_uxer_cinema_icons[i].icon_id;
        CHECK(uxer_hook_get_item_icon(m) == exp);
        CHECK((exp >> 24u) == 2u);
    }
    /* Stock non-Cinema-Lab MIDs (including old collided didx values!) stay 100% passthrough (return 0) */
    CHECK(uxer_hook_get_item_icon(0x0000u) == 0u);
    CHECK(uxer_hook_get_item_icon(0x01AFu) == 0u);
    CHECK(uxer_hook_get_item_icon(0x018Cu) == 0u);
    CHECK(uxer_hook_get_item_icon(0x02A3u) == 0u);
    CHECK(uxer_hook_get_item_icon(0x0441u) == 0u);
    CHECK(uxer_hook_get_item_icon(0x0454u) == 0u);
    CHECK(uxer_hook_get_item_icon(0x01E1u) == 0u);
    CHECK(uxer_hook_get_item_icon(0x05FFu) == 0u);
    /* Full 8-row deterministic 1-to-1 Sony menu radio bijection + UX_PRIO_ACTION toast + redraw check */
    for (u32 r = 0u; r < UXER_NROWS; r++) {
        u32 t0 = g_mock_toasts, r0 = g_mock_redraws;
        uxer_set(r);
        CHECK(uxer_get() == r);
        CHECK(uxer_commit(UXER_ALIASES[r]) == 1u);
        CHECK(uxer_get() == r);
        CHECK(g_mock_toasts == t0 + 1u && g_mock_toast_prio == UX_PRIO_ACTION && g_mock_redraws == r0 + 1u);
    }
    /* Row 0 ("Off") & Row 4 (2x ISO only) immediately restore stock icon passthrough */
    CHECK(uxer_commit(UXER_ALIASES[0]) == 1u);
    CHECK((g_uxer_host_data.feature_mask & UXER_F_ICONS) == 0u);
    CHECK(uxer_hook_get_item_icon(0x009Au) == 0u);
    CHECK(uxer_commit(UXER_ALIASES[4]) == 1u);
    CHECK((g_uxer_host_data.feature_mask == UXER_F_ISO_DTAP) && uxer_hook_get_item_icon(0x009Au) == 0u);
    CHECK(uxer_commit(UXER_ALIASES[2]) == 1u);
    CHECK(g_uxer_host_data.feature_mask == UXER_F_ICONS && uxer_hook_get_item_icon(0x009Au) == 0x02003C34u);
    CHECK(uxer_commit(UXER_ALIASES[1]) == 1u); /* Restore All UX Pro for subsequent checks */

    /* 3. Playback Custom Film-Roll ID Badge (all 12 custom stocks + stock Sony + RGBA4444 & ABGR8888!) */
    static u16 fb16[640u * 480u];
    static u32 fb32[1024u * 768u];
    const u32 cl_slots[6] = { 4u, 5u, 17u, 18u, 6u, 7u };
    const char *exp_fuji[6]  = { "CLASSIC CHROME", "CLASSIC NEG", "REALA ACE", "NOSTALGIC NEG", "VELVIA 50", "RICOH POSITIVE" };
    const char *exp_kodak[6] = { "PORTRA 400", "GOLD 200", "KODACHROME 64", "CINESTILL 800T", "EKTAR 100", "AEROCOLOR 2460" };
    for (u32 s = 0u; s < 6u; s++) {
        char buf[32]; u16 acc = 0u;
        CHECK(uxer_format_film_badge(1u, cl_slots[s], 0u, buf, sizeof(buf), &acc) > 0u);
        CHECK(strstr(buf, exp_fuji[s]) != NULL && acc == UXER_C_BORDER_TEAL);
        CHECK(uxer_format_film_badge(2u, cl_slots[s], 0u, buf, sizeof(buf), &acc) > 0u);
        CHECK(strstr(buf, exp_kodak[s]) != NULL && acc == UXER_C_BORDER_GOLD);
    }
    /* Stock roll fallback + inhibited suppression */
    {
        char buf[32]; u16 acc = 0u;
        CHECK(uxer_format_film_badge(0u, 5u, 0u, buf, sizeof(buf), &acc) > 0u);
        CHECK(strstr(buf, "SONY FL") != NULL && acc == UXER_C_BORDER_SLATE);
        CHECK(uxer_format_film_badge(2u, 4u, 1u, buf, sizeof(buf), &acc) == 0u);
        CHECK(uxer_format_film_badge(2u, 16u, 0u, buf, sizeof(buf), &acc) == 0u);
    }

    /* Playback OffBitmap rendering on LCD 640x480 (fmt=1 RGBA4444) & EVF 1024x768 (fmt=2 ABGR8888) */
    g_mock_sm        = 4u; /* Playback */
    g_mock_sid       = 54u; /* scr7146_0001_still_withinfo */
    g_mock_film_roll = 2u;
    g_mock_cl_val    = 18u; /* FL3 -> CINESTILL 800T */
    CHECK(uxer_render_offbitmap(NULL, 0u, 0u, 0u, 0u, 4u) == 1u);
    memset(fb16, 0, sizeof(fb16));
    /* Place an opaque Sony HUD sentinel pixel inside the badge bbox -> MUST stay untouched (Porter-Duff UNDER!) */
    fb16[44u * 640u + 20u] = 0xF00Fu; /* Opaque red (da == 15) */
    CHECK(uxer_render_offbitmap(fb16, 640u, 480u, 640u, 1u, 4u) == 1u);
    CHECK(count_nonzero_u16(fb16, 640u * 480u) > 600u);
    CHECK(fb16[44u * 640u + 20u] == 0xF00Fu); /* Opaque Sony HUD pixel preserved! */

    memset(fb32, 0, sizeof(fb32));
    fb32[90u * 1024u + 40u] = 0xFF112233u; /* Opaque ABGR8888 sentinel */
    CHECK(uxer_render_offbitmap(fb32, 1024u, 768u, 1024u, 2u, 4u) == 1u);
    CHECK(count_nonzero_u32(fb32, 1024u * 768u) > 2000u);
    CHECK(fb32[90u * 1024u + 40u] == 0xFF112233u);

    /* Playback error/noinfo screen MUST suppress badge cleanly */
    g_mock_sid = 57u; /* scr7146_0001_still_noinfo */
    CHECK(uxer_render_offbitmap(NULL, 0u, 0u, 0u, 0u, 4u) == 0u);
    g_mock_sid = 56u; /* scr7146_0001_error_withinfo */
    CHECK(uxer_render_offbitmap(NULL, 0u, 0u, 0u, 0u, 4u) == 0u);

    /* 4. 350 ms Double-Tap ISO Button -> Toggle Auto-ISO FSM */
    reset_env();
    uxer_commit(UXER_ALIASES[1]); /* All UX Pro */
    g_mock_sm  = 2u;
    g_mock_sid = 0u;  /* LiveView */
    g_mock_iso = 14u; /* ISO 800 (Ver. 2.01 PRM 0x063B enum 14) */
    {
        u32 ev[4] = { 0u, 0u, UXER_EV_ISO_ON, 0u };
        /* Single tap -> passes through, 0 IPC */
        g_mock_ms = 2000ULL;
        uxer_hook_iso_event(ev);
        CHECK(ev[2] == UXER_EV_ISO_ON && g_mock_ipc_calls == 0u);

        /* Bounce (< 25 ms) -> rejected, 0 IPC */
        g_mock_ms = 2010ULL;
        uxer_hook_iso_event(ev);
        CHECK(ev[2] == UXER_EV_ISO_ON && g_mock_ipc_calls == 0u);
        CHECK(g_uxer_host_data.iso_fsm.bounce_reject_cnt == 1u);

        /* Tap 2 at +280 ms (<= 350 ms, even if sid transitioned to ISO popup 0xD7!) -> toggles Manual 800 -> AUTO (0) */
        g_mock_ms  = 2280ULL;
        g_mock_sid = UXER_SID_ISO_POPUP;
        uxer_hook_iso_event(ev);
        CHECK(g_mock_ipc_calls == 1u && g_mock_ipc_last == 0u && g_mock_iso == 0u);
        CHECK(g_uxer_host_data.iso_fsm.saved_manual_iso == 14u);
        CHECK(strcmp(g_mock_toast_txt, "ISO * AUTO") == 0);

        /* Triple-tap within 200 ms cooldown -> ignored! */
        g_mock_ms = 2400ULL;
        uxer_hook_iso_event(ev);
        CHECK(g_mock_ipc_calls == 1u);

        /* New double-tap after cooldown (in LiveView) -> toggles AUTO (0) -> saved Manual ISO 800 (13)! */
        g_mock_sid = 0u;
        g_mock_ms  = 3000ULL;
        ev[2] = UXER_EV_ISO_ON;
        uxer_hook_iso_event(ev);
        CHECK(ev[2] == UXER_EV_ISO_ON && g_mock_ipc_calls == 1u);
        g_mock_ms = 3350ULL; /* Exact 350 ms boundary! */
        ev[2] = UXER_EV_ISO_ON;
        uxer_hook_iso_event(ev);
        CHECK(ev[2] == UXER_EV_NOOP_SENTINEL);
        CHECK(g_mock_ipc_calls == 2u && g_mock_ipc_last == 14u && g_mock_iso == 14u);
        CHECK(strcmp(g_mock_toast_txt, "ISO * 800") == 0);

        /* Slow double-tap (> 350 ms = 351 ms) -> does NOT trigger toggle! */
        g_mock_ms = 4000ULL;
        ev[2] = UXER_EV_ISO_ON;
        uxer_hook_iso_event(ev);
        g_mock_ms = 4351ULL;
        ev[2] = UXER_EV_ISO_ON;
        uxer_hook_iso_event(ev);
        CHECK(g_mock_ipc_calls == 2u);

        /* Ver. 2.01 exact 0..41 PRM 0x063B enum table + 0x2A ("-") invalid guard */
        CHECK(uxer_iso_idx_to_value(0u)  == 0u);
        CHECK(uxer_iso_idx_to_value(1u)  == 40u);
        CHECK(uxer_iso_idx_to_value(2u)  == 50u);
        CHECK(uxer_iso_idx_to_value(5u)  == 100u);
        CHECK(uxer_iso_idx_to_value(14u) == 800u);
        CHECK(uxer_iso_idx_to_value(38u) == 204800u);
        CHECK(uxer_iso_idx_to_value(41u) == 409600u);
        CHECK(uxer_iso_idx_to_value(42u) == 0u);

        /* Verify 15-word PID 0x4029 payload preserves ALL 13 live Sony PRMs (ISO Auto Min/Max/Min-SS!) */
        {
            const u32 live13[13] = {
                5u, 26u, 5u, 23u, 1u, 2u, 11u, 0u, 3u, 1u, 0u, 14u, 2u
            };
            u32 in_pkt[15];
            uxer_pack_iso_4029_in(in_pkt, 0x12345678u, 0u, live13);
            CHECK(in_pkt[0] == 0x12345678u && in_pkt[1] == 0u);
            for (u32 k = 0u; k < 13u; k++) CHECK(in_pkt[2u + k] == live13[k]);
            uxer_pack_iso_4029_in(in_pkt, 0x12345679u, 14u, live13);
            CHECK(in_pkt[0] == 0x12345679u && in_pkt[1] == 14u);
            CHECK(in_pkt[2] == 5u && in_pkt[3] == 26u && in_pkt[7] == 2u && in_pkt[8] == 11u);
        }

        /* Invalid / inhibited ISO (0x2A "-") -> cleanly suppressed, 0 IPC! */
        g_mock_iso = UXER_ISO_INVALID_IDX;
        g_mock_ms  = 4600ULL;
        ev[2] = UXER_EV_ISO_ON;
        uxer_hook_iso_event(ev);
        g_mock_ms  = 4700ULL;
        uxer_hook_iso_event(ev);
        CHECK(g_mock_ipc_calls == 2u);
        g_mock_iso = 14u;

        /* Menu / Playback guard -> 0 IPC! */
        g_mock_sm  = 4u;
        g_mock_ms  = 5000ULL;
        ev[2] = UXER_EV_ISO_ON;
        uxer_hook_iso_event(ev);
        g_mock_ms  = 5100ULL;
        uxer_hook_iso_event(ev);
        CHECK(g_mock_ipc_calls == 2u);
    }

    /* 5. Simultaneous Histogram + 2-Axis Level Coexistence & Rendering */
    reset_env();
    uxer_commit(UXER_ALIASES[1]); /* All UX Pro -> dual_mode = AUTO_PAIR */
    g_mock_sm   = 2u;
    g_mock_sid  = 0u;
    g_mock_roll = 4;    /* +0.4 deg -> emerald locked */
    g_mock_pitch = -3;  /* -0.3 deg -> emerald locked */

    /* DISP = ALL_INFO in Auto Pair -> 0 draw */
    g_mock_disp = UXER_DISP_ALL_INFO;
    CHECK(uxer_render_offbitmap(NULL, 0u, 0u, 0u, 0u, 2u) == 0u);

    /* DISP = HISTOGRAM (2) -> draws 2-Axis Level ONLY! */
    g_mock_disp = UXER_DISP_HISTOGRAM;
    memset(fb16, 0, sizeof(fb16));
    CHECK(uxer_render_offbitmap(fb16, 640u, 480u, 640u, 1u, 2u) == 1u);
    CHECK(g_uxer_host_data.dual_level_draws == 1u && g_uxer_host_data.dual_hist_draws == 0u);
    CHECK(count_nonzero_u16(fb16, 640u * 480u) > 200u);

    /* Yields level automatically when cinema_vitals is already drawing its level! */
    g_mock_vitals_lvl = 1u;
    CHECK(uxer_render_offbitmap(NULL, 0u, 0u, 0u, 0u, 2u) == 0u);
    g_mock_vitals_lvl = 0u;

    /* DISP = LEVEL (3) -> draws 128-bin HW Luma Histogram ONLY (with highlight clip test)! */
    g_mock_disp = UXER_DISP_LEVEL;
    g_mock_hist[126] = 4000u; g_mock_hist[127] = 4000u;
    memset(fb16, 0, sizeof(fb16));
    CHECK(uxer_render_offbitmap(fb16, 640u, 480u, 640u, 1u, 2u) == 1u);
    CHECK(g_uxer_host_data.dual_hist_draws == 1u && g_uxer_host_data.dual_level_draws == 1u);
    CHECK(count_nonzero_u16(fb16, 640u * 480u) > 1500u);

    /* Yields histogram automatically when scope_osd is active! */
    g_mock_scope_mode = 1u; /* Waveform -> yields histogram cleanly without triggering ELZ/FC legend */
    CHECK(uxer_render_offbitmap(NULL, 0u, 0u, 0u, 0u, 2u) == 0u);
    g_mock_scope_mode = 0u;

    /* Row 7 ("All + Always H+L") -> Always Both -> draws BOTH on DISP=ALL_INFO on 1024x768 EVF! */
    CHECK(uxer_commit(UXER_ALIASES[7]) == 1u);
    CHECK(g_uxer_host_data.dual_mode == UXER_DUAL_ALWAYS_BOTH && uxer_get() == 7u);
    g_mock_disp = UXER_DISP_ALL_INFO;
    g_mock_sid  = 1u; /* EVF LiveView */
    memset(fb32, 0, sizeof(fb32));
    CHECK(uxer_render_offbitmap(fb32, 1024u, 768u, 1024u, 2u, 2u) == 1u);
    CHECK(g_uxer_host_data.dual_level_draws == 2u && g_uxer_host_data.dual_hist_draws == 2u);
    CHECK(count_nonzero_u32(fb32, 1024u * 768u) > 8000u);

    /* DISP = NO_INFO, MONITOR_OFF, Swipe Clean Mute, and Row 0 "Off" all suppress cleanly */
    g_mock_disp = UXER_DISP_NO_INFO;
    CHECK(uxer_render_offbitmap(NULL, 0u, 0u, 0u, 0u, 2u) == 0u);
    g_mock_disp = UXER_DISP_MONITOR_OFF;
    CHECK(uxer_render_offbitmap(NULL, 0u, 0u, 0u, 0u, 2u) == 0u);
    g_mock_disp = UXER_DISP_ALL_INFO;
    g_mock_swipe_mute = 1u;
    CHECK(uxer_render_offbitmap(NULL, 0u, 0u, 0u, 0u, 2u) == 0u);
    g_mock_swipe_mute = 0u;

    /* Row 6 ("Icons+Badge+Dual", 2x ISO OFF), Row 5 ("Dual Hist + Level"), Row 3 ("Playback Film Badge"), Row 0 ("Off") */
    CHECK(uxer_commit(UXER_ALIASES[6]) == 1u);
    CHECK(g_uxer_host_data.feature_mask == (UXER_F_ICONS | UXER_F_PB_BADGE | UXER_F_DUAL_DISP) && uxer_get() == 6u);
    CHECK((g_uxer_host_data.feature_mask & UXER_F_ISO_DTAP) == 0u);
    CHECK(uxer_commit(UXER_ALIASES[5]) == 1u);
    CHECK(g_uxer_host_data.feature_mask == UXER_F_DUAL_DISP && g_uxer_host_data.dual_mode == UXER_DUAL_AUTO_PAIR && uxer_get() == 5u);
    CHECK(uxer_commit(UXER_ALIASES[3]) == 1u);
    CHECK(g_uxer_host_data.feature_mask == UXER_F_PB_BADGE && uxer_get() == 3u);
    CHECK(uxer_commit(UXER_ALIASES[0]) == 1u);
    CHECK(g_uxer_host_data.feature_mask == 0u && g_uxer_host_data.dual_mode == UXER_DUAL_OFF && uxer_get() == 0u);

    /* 6. Roll/Pitch bounds fuzz across all angles (-1800..+1800) -> 0 OOB / 0 crashes */
    uxer_commit(UXER_ALIASES[1]);
    g_mock_disp = UXER_DISP_HISTOGRAM;
    g_mock_sid  = 0u;
    for (i32 r = -1800; r <= 1800; r += 300) {
        for (i32 p = -1800; p <= 1800; p += 300) {
            g_mock_roll = r; g_mock_pitch = p;
            CHECK(uxer_render_offbitmap(fb16, 640u, 480u, 640u, 1u, 2u) == 1u);
        }
    }

    /* 6b. ScreenManager z-order resolver unit check (Menu/Dialog/LiveView) */
    {
        u64 view9[9] = { 0 };
        u64 ctrl3[3] = { 0 };
        u32 sid3[3]  = { 0u, 0x31Au, 0x4B7u };
        ctrl3[0] = 1ULL;
        CHECK(uxer_resolve_scrmgr_top_sid(view9, ctrl3, sid3) == 0u);
        view9[1] = 1ULL; sid3[0] = 0x2E1u;
        CHECK(uxer_resolve_scrmgr_top_sid(view9, ctrl3, sid3) == 0x2E1u);
        ctrl3[1] = 1ULL; sid3[1] = 0xD7u;
        CHECK(uxer_resolve_scrmgr_top_sid(view9, ctrl3, sid3) == 0xD7u);
        ctrl3[2] = 1ULL; sid3[2] = 0x4B7u;
        CHECK(uxer_resolve_scrmgr_top_sid(view9, ctrl3, sid3) == 0x4B7u);
        CHECK(uxer_resolve_scrmgr_top_sid(NULL, ctrl3, sid3) == 0x4B7u);
    }

    /* 6c. Wave 41 Unified NATV Bus, All 4 Card Kinds, Pills, ELZ/FC/IRE Scale Legend, & Key Router */
    {
        reset_env();
        /* Verify NATV bus auto-stamps magic/version on avail/render EVEN when feature_mask == 0! */
        CHECK(g_uxer_host_data.natv.magic == 0u);
        CHECK(uxer_commit(UXER_ALIASES[0]) == 1u); /* Row 0 "Off" -> feature_mask == 0! */
        CHECK(g_uxer_host_data.feature_mask == 0u);
        CHECK(uxer_avail() == 0u);
        CHECK(g_uxer_host_data.natv.magic == NATV_MAGIC && g_uxer_host_data.natv.version == NATV_VERSION);

        /* A. NATV_KIND_CARD_QR with real 21x21 QR finder pattern -> renders EVEN when feature_mask == 0! */
        struct natv_card c;
        natv_zero_card(&c);
        c.src_id   = NATV_SRC_WIFI_GALLERY;
        c.kind     = NATV_KIND_CARD_QR;
        c.accent   = NATV_ACCENT_CYAN;
        c.flags    = NATV_F_DISMISS_MENU | NATV_F_CAPTURE_CENTER | NATV_F_CAPTURE_LR | NATV_F_AUTO_HIDE_REC;
        c.qr_dim   = 21u;
        c.prog_cur = 2u;
        natv_copy_str(c.title, NATV_TITLE_CAP, "WIFI GALLERY");
        natv_copy_str(c.line1, NATV_LINE_CAP,  "HTTP://192.168.1.1:8080");
        natv_copy_str(c.line2, NATV_LINE_CAP,  "PIN: 482913 * AP MODE");
        natv_copy_str(c.line3, NATV_LINE_CAP,  "SCAN WITH PHONE CAMERA");
        natv_copy_str(c.hints, NATV_HINTS_CAP, "[CTR] NEW PIN  [MENU] HIDE");
        for (u32 y = 0u; y < 7u; y++) {
            for (u32 x = 0u; x < 7u; x++) {
                int dark = (x == 0u || x == 6u || y == 0u || y == 6u || (x >= 2u && x <= 4u && y >= 2u && y <= 4u));
                natv_qr_set_bit(c.qr_bits, 21u, x, y, dark);
                natv_qr_set_bit(c.qr_bits, 21u, 14u + x, y, dark);
                natv_qr_set_bit(c.qr_bits, 21u, x, 14u + y, dark);
            }
        }
        CHECK(natv_publish_card(&g_uxer_host_data.natv, &c) == 1u);
        g_mock_sm  = 2u;
        g_mock_sid = 0u;
        CHECK(uxer_render_offbitmap(NULL, 0u, 0u, 0u, 0u, 2u) == 1u);
        memset(fb16, 0, sizeof(fb16));
        CHECK(uxer_render_offbitmap(fb16, 640u, 480u, 640u, 1u, 2u) == 1u);
        CHECK(count_nonzero_u16(fb16, 640u * 480u) > 40000u);
        CHECK(g_uxer_host_data.natv.active_kind == NATV_KIND_CARD_QR);

        /* Verify pure white quiet-zone & pure black dark QR module exist in fb16 */
        {
            u32 white_cnt = 0u, black_cnt = 0u;
            for (u32 i = 0u; i < 640u * 480u; i++) {
                if (fb16[i] == UXER_C_WHITE) white_cnt++;
                if (fb16[i] == UXER_C_BLACK) black_cnt++;
            }
            CHECK(white_cnt > 12000u && black_cnt > 3000u);
        }

        /* Auto-hide on REC when NATV_F_AUTO_HIDE_REC is set */
        g_mock_rec = 1u;
        CHECK(uxer_render_offbitmap(NULL, 0u, 0u, 0u, 0u, 2u) == 0u);
        g_mock_rec = 0u;

        /* Clean View / Swipe Mute hides card WITHOUT NATV_F_HOLD_IN_CLEAN, keeps WITH NATV_F_HOLD_IN_CLEAN */
        g_mock_swipe_mute = 1u;
        CHECK(uxer_render_offbitmap(NULL, 0u, 0u, 0u, 0u, 2u) == 0u);
        c.flags |= NATV_F_HOLD_IN_CLEAN;
        CHECK(natv_publish_card(&g_uxer_host_data.natv, &c) == 2u);
        CHECK(uxer_render_offbitmap(NULL, 0u, 0u, 0u, 0u, 2u) == 1u);
        g_mock_swipe_mute = 0u;

        /* B. Hardware Key Router: opening held key seeded (no false trigger), edge + debounce + MENU dismiss */
        CHECK(natv_clear_card(&g_uxer_host_data.natv, NATV_SRC_WIFI_GALLERY) == 1);
        CHECK(uxer_render_offbitmap(fb16, 640u, 480u, 640u, 1u, 2u) == 0u); /* Reset key-router card_was_active */
        CHECK(natv_publish_card(&g_uxer_host_data.natv, &c) > 0u);
        u32 last_aseq = 0u;
        g_mock_ms = 10000ULL;
        g_mock_hw_keys = UXER_KM_CENTER; /* Held on card open -> seeded, MUST NOT trigger! */
        CHECK(uxer_render_offbitmap(fb16, 640u, 480u, 640u, 1u, 2u) == 1u);
        CHECK(natv_poll_action(&g_uxer_host_data.natv, NATV_SRC_WIFI_GALLERY, &last_aseq) == NATV_KEY_NONE);
        /* Release, then press CENTER -> routes NATV_KEY_CENTER! */
        g_mock_ms = 10050ULL; g_mock_hw_keys = 0u;
        CHECK(uxer_render_offbitmap(fb16, 640u, 480u, 640u, 1u, 2u) == 1u);
        g_mock_ms = 10200ULL; g_mock_hw_keys = UXER_KM_CENTER;
        CHECK(uxer_render_offbitmap(fb16, 640u, 480u, 640u, 1u, 2u) == 1u);
        CHECK(natv_poll_action(&g_uxer_host_data.natv, NATV_SRC_WIFI_GALLERY, &last_aseq) == NATV_KEY_CENTER);
        /* Bounce < 120 ms rejected */
        g_mock_ms = 10230ULL; g_mock_hw_keys = 0u;
        CHECK(uxer_render_offbitmap(fb16, 640u, 480u, 640u, 1u, 2u) == 1u);
        g_mock_ms = 10260ULL; g_mock_hw_keys = UXER_KM_RIGHT;
        CHECK(uxer_render_offbitmap(fb16, 640u, 480u, 640u, 1u, 2u) == 1u);
        CHECK(natv_poll_action(&g_uxer_host_data.natv, NATV_SRC_WIFI_GALLERY, &last_aseq) == NATV_KEY_NONE);
        /* After >= 120 ms debounce -> RIGHT routed! */
        g_mock_ms = 10300ULL; g_mock_hw_keys = 0u;
        CHECK(uxer_render_offbitmap(fb16, 640u, 480u, 640u, 1u, 2u) == 1u);
        g_mock_ms = 10360ULL; g_mock_hw_keys = UXER_KM_RIGHT;
        CHECK(uxer_render_offbitmap(fb16, 640u, 480u, 640u, 1u, 2u) == 1u);
        CHECK(natv_poll_action(&g_uxer_host_data.natv, NATV_SRC_WIFI_GALLERY, &last_aseq) == NATV_KEY_RIGHT);
        /* Press MENU -> clears card & pushes NATV_KEY_MENU! */
        g_mock_ms = 10520ULL; g_mock_hw_keys = UXER_KM_MENU;
        (void)uxer_render_offbitmap(fb16, 640u, 480u, 640u, 1u, 2u);
        CHECK(g_uxer_host_data.natv.card.seq == 0u);
        CHECK(natv_poll_action(&g_uxer_host_data.natv, NATV_SRC_WIFI_GALLERY, &last_aseq) == NATV_KEY_MENU);
        g_mock_hw_keys = 0u;

        /* C. CARD_CENTER + ttl_ms auto-expiry */
        natv_zero_card(&c);
        c.src_id   = NATV_SRC_SLATE;
        c.kind     = NATV_KIND_CARD_CENTER;
        c.accent   = NATV_ACCENT_GOLD;
        c.ttl_ms   = 500u;
        c.prog_cur = 1u;
        c.prog_max = 4u;
        natv_copy_str(c.title, NATV_TITLE_CAP, "DIGITAL SLATE");
        natv_copy_str(c.line1, NATV_LINE_CAP,  "ROLL R01 * SC 01 * TK 01");
        natv_copy_str(c.line2, NATV_LINE_CAP,  "TC 01:24:18:12 * 24FPS");
        natv_copy_str(c.hints, NATV_HINTS_CAP, "[CTR] CLAP [R] TK+1 [L] SC+1 [MENU] HIDE");
        CHECK(natv_publish_card(&g_uxer_host_data.natv, &c) > 0u);
        g_mock_ms = 20000ULL;
        memset(fb16, 0, sizeof(fb16));
        CHECK(uxer_render_offbitmap(fb16, 640u, 480u, 640u, 1u, 2u) == 1u);
        CHECK(count_nonzero_u16(fb16, 640u * 480u) > 20000u);
        g_mock_ms = 20499ULL;
        CHECK(uxer_render_offbitmap(fb16, 640u, 480u, 640u, 1u, 2u) == 1u);
        g_mock_ms = 20500ULL; /* Exact ttl_ms expiry -> auto-cleared! */
        CHECK(uxer_render_offbitmap(fb16, 640u, 480u, 640u, 1u, 2u) == 0u);
        CHECK(g_uxer_host_data.natv.card.seq == 0u);

        /* D. RETICLE_METER + STRIP_BOTTOM (Dual Meters, Focus Ruler, Scrubber) on both RGBA4444 & ABGR8888 */
        natv_zero_card(&c);
        c.src_id = NATV_SRC_FIELD_TRIG; c.kind = NATV_KIND_RETICLE_METER; c.accent = NATV_ACCENT_GOLD;
        c.meter_l = 62u; c.meter_aux = 75u;
        natv_copy_str(c.title, NATV_TITLE_CAP, "FIELD TRIGGER * MOTION");
        natv_copy_str(c.line1, NATV_LINE_CAP,  "SENS 75% * SHOTS 04");
        natv_copy_str(c.hints, NATV_HINTS_CAP, "[L/R] SENS  [MENU] BG");
        CHECK(natv_publish_card(&g_uxer_host_data.natv, &c) > 0u);
        memset(fb16, 0, sizeof(fb16));
        CHECK(uxer_render_offbitmap(fb16, 640u, 480u, 640u, 1u, 2u) == 1u);
        CHECK(count_nonzero_u16(fb16, 640u * 480u) > 8000u);

        natv_zero_card(&c);
        c.src_id = NATV_SRC_USB_MIC; c.kind = NATV_KIND_STRIP_BOTTOM; c.accent = NATV_ACCENT_TEAL;
        c.flags = NATV_F_DUAL_METERS | NATV_F_DISMISS_MENU;
        c.meter_l = 70u; c.meter_r = 84u; c.meter_aux = 75u;
        natv_copy_str(c.title, NATV_TITLE_CAP, "USB-C AUDIO");
        natv_copy_str(c.line1, NATV_LINE_CAP,  "48KHZ 16B * LIVE");
        natv_copy_str(c.hints, NATV_HINTS_CAP, "[MENU] MINIMIZE");
        CHECK(natv_publish_card(&g_uxer_host_data.natv, &c) > 0u);
        memset(fb32, 0, sizeof(fb32));
        CHECK(uxer_render_offbitmap(fb32, 1024u, 768u, 1024u, 2u, 2u) == 1u);
        CHECK(count_nonzero_u32(fb32, 1024u * 768u) > 40000u);

        natv_zero_card(&c);
        c.src_id = NATV_SRC_RACK; c.kind = NATV_KIND_STRIP_BOTTOM; c.accent = NATV_ACCENT_CYAN;
        c.flags = NATV_F_RULER_MODE;
        c.meter_l = 15u; c.meter_r = 55u; c.meter_aux = 85u;
        natv_copy_str(c.title, NATV_TITLE_CAP, "FOCUS RACK A-B");
        natv_copy_str(c.line1, NATV_LINE_CAP,  "A 1.2M --*-- B 3.8M");
        CHECK(natv_publish_card(&g_uxer_host_data.natv, &c) > 0u);
        memset(fb16, 0, sizeof(fb16));
        CHECK(uxer_render_offbitmap(fb16, 640u, 480u, 640u, 1u, 2u) == 1u);
        CHECK(count_nonzero_u16(fb16, 640u * 480u) > 12000u);

        natv_zero_card(&c);
        c.src_id = NATV_SRC_RECIPE; c.kind = NATV_KIND_STRIP_BOTTOM; c.accent = NATV_ACCENT_GOLD;
        c.prog_cur = 3u; c.prog_max = 8u;
        natv_copy_str(c.title, NATV_TITLE_CAP, "FILM RECIPE");
        natv_copy_str(c.line1, NATV_LINE_CAP,  "PORTRA 400 * +2 WARM");
        CHECK(natv_publish_card(&g_uxer_host_data.natv, &c) > 0u);
        memset(fb16, 0, sizeof(fb16));
        CHECK(uxer_render_offbitmap(fb16, 640u, 480u, 640u, 1u, 2u) == 1u);
        CHECK(count_nonzero_u16(fb16, 640u * 480u) > 12000u);
        CHECK(natv_clear_card(&g_uxer_host_data.natv, NATV_SRC_RECIPE) == 1);

        /* E. 4 Simultaneous Passive Corner Pills + REC / PROG / Astro Red / Swipe Mute rules */
        CHECK(natv_publish_pill(&g_uxer_host_data.natv, NATV_SRC_MELANIN, NATV_ACCENT_GOLD, NATV_PF_SHOW_REC, 0u, 0u, "MST 7-8 * 52 IRE") > 0u);
        CHECK(natv_publish_pill(&g_uxer_host_data.natv, NATV_SRC_LIVE_PHOTO, NATV_ACCENT_TEAL, NATV_PF_SHOW_REC | NATV_PF_SHOW_PROG, 60u, 100u, "LIVE 3S SAVE") > 0u);
        CHECK(natv_publish_pill(&g_uxer_host_data.natv, NATV_SRC_FACE_AF, NATV_ACCENT_CYAN, NATV_PF_SHOW_PROG, 78u, 100u, "BURST 78%") > 0u);
        CHECK(natv_publish_pill(&g_uxer_host_data.natv, NATV_SRC_VINTAGE_LENS, NATV_ACCENT_CYAN, NATV_PF_LEFT_STACK | NATV_PF_SHOW_REC, 0u, 0u, "50MM F1.4 IBIS") > 0u);
        memset(fb16, 0, sizeof(fb16));
        CHECK(uxer_render_offbitmap(fb16, 640u, 480u, 640u, 1u, 2u) == 1u);
        CHECK(g_uxer_host_data.natv.active_pills == 4u);
        CHECK(count_nonzero_u16(fb16, 640u * 480u) > 4000u);
        /* During REC: only pills with NATV_PF_SHOW_REC stay (3 of 4)! */
        g_mock_rec = 1u;
        memset(fb16, 0, sizeof(fb16));
        CHECK(uxer_render_offbitmap(fb16, 640u, 480u, 640u, 1u, 2u) == 1u);
        CHECK(g_uxer_host_data.natv.active_pills == 3u);
        g_mock_rec = 0u;
        /* Swipe Clean Mute & Astro Red (scope_mode == 10) suppress ALL passive pills! */
        g_mock_swipe_mute = 1u;
        CHECK(uxer_render_offbitmap(NULL, 0u, 0u, 0u, 0u, 2u) == 0u);
        g_mock_swipe_mute = 0u;
        g_mock_scope_mode = 10u; /* Astro Night Red */
        CHECK(uxer_render_offbitmap(NULL, 0u, 0u, 0u, 0u, 2u) == 0u);
        g_mock_scope_mode = 0u;
        CHECK(natv_clear_pill(&g_uxer_host_data.natv, NATV_SRC_MELANIN) == 1);
        CHECK(natv_clear_pill(&g_uxer_host_data.natv, NATV_SRC_LIVE_PHOTO) == 1);
        CHECK(natv_clear_pill(&g_uxer_host_data.natv, NATV_SRC_FACE_AF) == 1);
        CHECK(natv_clear_pill(&g_uxer_host_data.natv, NATV_SRC_VINTAGE_LENS) == 1);

        /* F. Right-Edge Vertical Stop / IRE Scale Legend (EL Zone mode=9, False Color mode=4, IRE Spectrum mode=5) */
        const u32 legend_modes[3] = { 4u, 5u, 9u };
        for (u32 k = 0u; k < 3u; k++) {
            g_mock_scope_mode = legend_modes[k];
            CHECK(uxer_render_offbitmap(NULL, 0u, 0u, 0u, 0u, 2u) == 1u);
            memset(fb16, 0, sizeof(fb16));
            CHECK(uxer_render_offbitmap(fb16, 640u, 480u, 640u, 1u, 2u) == 1u);
            CHECK(count_nonzero_u16(fb16, 640u * 480u) > 5000u);
            /* Respects Swipe Clean Mute & HUD=Off! */
            g_mock_swipe_mute = 1u;
            CHECK(uxer_render_offbitmap(NULL, 0u, 0u, 0u, 0u, 2u) == 0u);
            g_mock_swipe_mute = 0u;
            g_mock_hud_off = 1u;
            CHECK(uxer_render_offbitmap(NULL, 0u, 0u, 0u, 0u, 2u) == 0u);
            g_mock_hud_off = 0u;
        }
        CHECK(g_uxer_host_data.legend_draws == 3u);
        g_mock_scope_mode = 0u;

        /* G. Wave 41 BLOCKER-1 Regression: Hidden cards in Clean Glass / HUD=Off / DISP=No Info
         *    NEVER swallow physical buttons, AND ttl_ms expires cleanly while hidden! */
        {
            u32 ev[4] = { 0u, 0u, 0u, 0u };
            u32 neut_before;
            natv_zero_card(&c);
            c.src_id  = NATV_SRC_FIELD_TRIG;
            c.kind    = NATV_KIND_RETICLE_METER;
            c.accent  = NATV_ACCENT_GOLD;
            c.flags   = NATV_F_CAPTURE_LR | NATV_F_CAPTURE_UD | NATV_F_DISMISS_MENU | NATV_F_AUTO_HIDE_REC;
            c.ttl_ms  = 0u;
            natv_copy_str(c.title, NATV_TITLE_CAP, "MOTION TRIGGER");
            CHECK(natv_publish_card(&g_uxer_host_data.natv, &c) > 0u);
            g_mock_sm = 2u; g_mock_sid = 0u; g_mock_rec = 0u;
            g_mock_swipe_mute = 0u; g_mock_hud_off = 0u;

            /* Normal LiveView: captured keys ARE neutralized */
            ev[2] = UXER_EV_ISO_ON;
            uxer_hook_iso_event(ev);
            CHECK(ev[2] == UXER_EV_NOOP_SENTINEL);
            ev[2] = UXER_EV_FUNC_DRIVE_ON;
            uxer_hook_iso_event(ev);
            CHECK(ev[2] == UXER_EV_NOOP_SENTINEL);
            ev[2] = UXER_EV_TACT_UP_ON;
            uxer_hook_iso_event(ev);
            CHECK(ev[2] == UXER_EV_NOOP_SENTINEL);

            /* 1) Clean Glass Double-Swipe (swipe_mute=1): hidden card MUST NOT swallow ANY key! */
            g_mock_swipe_mute = 1u;
            CHECK(uxer_render_offbitmap(NULL, 0u, 0u, 0u, 0u, 2u) == 0u);
            neut_before = g_uxer_host_data.natv_ev_neutralized;
            const u32 keys4[4] = { UXER_EV_ISO_ON, UXER_EV_FUNC_DRIVE_ON, UXER_EV_TACT_UP_ON, UXER_EV_TACT_MENU_ON };
            for (u32 k = 0u; k < 4u; k++) {
                ev[2] = keys4[k];
                uxer_hook_iso_event(ev);
                CHECK(ev[2] == keys4[k]);
            }
            CHECK(g_uxer_host_data.natv_ev_neutralized == neut_before);
            CHECK(g_uxer_host_data.natv.card.seq != 0u);
            g_mock_swipe_mute = 0u;

            /* 2) Cinema HUD=Off (hud_off=1): hidden card MUST NOT swallow ANY key! */
            g_mock_hud_off = 1u;
            CHECK(uxer_render_offbitmap(NULL, 0u, 0u, 0u, 0u, 2u) == 0u);
            neut_before = g_uxer_host_data.natv_ev_neutralized;
            for (u32 k = 0u; k < 4u; k++) {
                ev[2] = keys4[k];
                uxer_hook_iso_event(ev);
                CHECK(ev[2] == keys4[k]);
            }
            CHECK(g_uxer_host_data.natv_ev_neutralized == neut_before);
            g_mock_hud_off = 0u;

            /* 3) Sony DISP=No Disp. Info (is_clean_sid in {2,4,9,10,11}): MUST NOT swallow ANY key! */
            const u32 clean_sids[5] = { 2u, 4u, 9u, 10u, 11u };
            for (u32 si = 0u; si < 5u; si++) {
                g_mock_sid = clean_sids[si];
                CHECK(uxer_render_offbitmap(NULL, 0u, 0u, 0u, 0u, 2u) == 0u);
                ev[2] = UXER_EV_ISO_ON;
                uxer_hook_iso_event(ev);
                CHECK(ev[2] == UXER_EV_ISO_ON);
                ev[2] = UXER_EV_TACT_MENU_ON;
                uxer_hook_iso_event(ev);
                CHECK(ev[2] == UXER_EV_TACT_MENU_ON);
            }

            /* 4) Explicit NATV_F_HOLD_IN_CLEAN: visible & captures in Clean Glass / HUD=Off,
             *    but STILL does not draw or swallow on Sony DISP=No Disp. Info (is_clean_sid)! */
            c.flags |= NATV_F_HOLD_IN_CLEAN;
            CHECK(natv_publish_card(&g_uxer_host_data.natv, &c) > 0u);
            g_mock_sid = 2u; /* DISP=No Info -> xpan_stills skips UXER, so never invisible capture */
            CHECK(uxer_render_offbitmap(NULL, 0u, 0u, 0u, 0u, 2u) == 0u);
            ev[2] = UXER_EV_ISO_ON;
            uxer_hook_iso_event(ev);
            CHECK(ev[2] == UXER_EV_ISO_ON);
            g_mock_sid = 0u; g_mock_swipe_mute = 1u; /* Clean Glass + HOLD_IN_CLEAN -> visible & captures! */
            CHECK(uxer_render_offbitmap(NULL, 0u, 0u, 0u, 0u, 2u) == 1u);
            ev[2] = UXER_EV_ISO_ON;
            uxer_hook_iso_event(ev);
            CHECK(ev[2] == UXER_EV_NOOP_SENTINEL);
            g_mock_swipe_mute = 0u;
            CHECK(natv_clear_card(&g_uxer_host_data.natv, NATV_SRC_FIELD_TRIG) == 1);

            /* 5) Hidden ttl_ms expiry via probe (Clean Glass / HUD=Off): expires cleanly in background! */
            natv_zero_card(&c);
            c.src_id = NATV_SRC_RECIPE;
            c.kind   = NATV_KIND_STRIP_BOTTOM;
            c.accent = NATV_ACCENT_GOLD;
            c.flags  = NATV_F_CAPTURE_LR | NATV_F_DISMISS_MENU | NATV_F_AUTO_HIDE_REC;
            c.ttl_ms = 3000u;
            natv_copy_str(c.title, NATV_TITLE_CAP, "FILM RECIPE");
            CHECK(natv_publish_card(&g_uxer_host_data.natv, &c) > 0u);
            g_mock_sid = 0u; g_mock_swipe_mute = 1u;
            g_mock_ms  = 50000ULL;
            CHECK(uxer_render_offbitmap(NULL, 0u, 0u, 0u, 0u, 2u) == 0u);
            CHECK(g_uxer_host_data.natv.card.stamp_ms == 50000u);
            CHECK(g_uxer_host_data.natv.card.seq != 0u);
            g_mock_ms  = 52999ULL;
            CHECK(uxer_render_offbitmap(NULL, 0u, 0u, 0u, 0u, 2u) == 0u);
            CHECK(g_uxer_host_data.natv.card.seq != 0u);
            g_mock_ms  = 53000ULL;
            CHECK(uxer_render_offbitmap(NULL, 0u, 0u, 0u, 0u, 2u) == 0u);
            CHECK(g_uxer_host_data.natv.card.seq == 0u);
            g_mock_swipe_mute = 0u;
            ev[2] = UXER_EV_ISO_ON;
            uxer_hook_iso_event(ev);
            CHECK(ev[2] == UXER_EV_ISO_ON); /* Expired card never swallows keys on return! */

            /* 6) Hidden ttl_ms expiry via uxer_hook_iso_event (DISP=No Info with 0 render probes)! */
            CHECK(natv_publish_card(&g_uxer_host_data.natv, &c) > 0u);
            g_mock_sid = 2u; g_mock_ms = 60000ULL;
            ev[2] = UXER_EV_ISO_ON;
            uxer_hook_iso_event(ev);
            CHECK(ev[2] == UXER_EV_ISO_ON);
            CHECK(g_uxer_host_data.natv.card.stamp_ms == 60000u);
            /* Return to normal LiveView after >= 3000 ms -> expires BEFORE capture check! */
            g_mock_sid = 0u; g_mock_ms = 63000ULL;
            ev[2] = UXER_EV_ISO_ON;
            uxer_hook_iso_event(ev);
            CHECK(ev[2] == UXER_EV_ISO_ON);
            CHECK(g_uxer_host_data.natv.card.seq == 0u);
        }
    }

    /* 6d. Wave 42 Native 6-Tile LiveView Cinema Command Deck (2x C2 FSM, Peer Validation,
     *     3x2 Nav, All 6 Live Peer Dispatches, Fail-Closed Unloaded, Auto-Close, Rendering!) */
    {
        /* A. Fail-Closed Peer Block Validator (uxer_validate_peer_block) across 80B SCOP + 64B peers */
        static u8 synth_blk[8192] __attribute__((aligned(4096)));
        static u8 synth_dp[4096]  __attribute__((aligned(4096)));
        memset(synth_blk, 0, sizeof(synth_blk));
        memset(synth_dp,  0, sizeof(synth_dp));
        u64 fake_appfw = 0x7000000000ULL;
        u64 blk_va = (u64)(uxer_uintptr)synth_blk;
        u64 dp_va  = (u64)(uxer_uintptr)synth_dp;
        uxer_peer_info_t pi;

        /* Valid 80-byte scope_hdr (avail_idx=10 @ +0x28 = 0x50, commit_idx=13 @ +0x34 = 0x8458) */
        u32 *h32 = (u32 *)synth_blk;
        u64 *h64 = (u64 *)synth_blk;
        h32[0]  = UXER_SCOPE_MAGIC;
        h32[1]  = 2u;
        h64[1]  = fake_appfw;
        h64[2]  = dp_va;
        h32[10] = 0x50u;
        h32[13] = 0x8458u;
        CHECK(uxer_validate_peer_block(blk_va + 0x50ULL, fake_appfw, UXER_SCOPE_MAGIC, 2u, 10u, 13u, &pi) == 1);
        CHECK(pi.blk == blk_va && pi.data == dp_va && pi.e_commit == 0x8458u && pi.version == 2u);

        /* Reject bad magic, bad version, bad appfw_base, mismatched e_avail, bad e_commit bounds, unaligned data, stock fn_va */
        h32[0] = 0xDEADBEEFu;
        CHECK(uxer_validate_peer_block(blk_va + 0x50ULL, fake_appfw, UXER_SCOPE_MAGIC, 2u, 10u, 13u, &pi) == 0);
        h32[0] = UXER_SCOPE_MAGIC;
        h32[1] = 3u;
        CHECK(uxer_validate_peer_block(blk_va + 0x50ULL, fake_appfw, UXER_SCOPE_MAGIC, 2u, 10u, 13u, &pi) == 0);
        h32[1] = 0u;
        CHECK(uxer_validate_peer_block(blk_va + 0x50ULL, fake_appfw, UXER_SCOPE_MAGIC, 2u, 10u, 13u, &pi) == 0);
        h32[1] = 2u;
        h64[1] = fake_appfw + 0x1000ULL;
        CHECK(uxer_validate_peer_block(blk_va + 0x50ULL, fake_appfw, UXER_SCOPE_MAGIC, 2u, 10u, 13u, &pi) == 0);
        h64[1] = fake_appfw;
        CHECK(uxer_validate_peer_block(blk_va + 0x40ULL, fake_appfw, UXER_SCOPE_MAGIC, 2u, 10u, 13u, &pi) == 0); /* e_avail mismatch */
        h32[13] = 0x3Cu; /* < 0x40 */
        CHECK(uxer_validate_peer_block(blk_va + 0x50ULL, fake_appfw, UXER_SCOPE_MAGIC, 2u, 10u, 13u, &pi) == 0);
        h32[13] = 0x10000u; /* >= 0x10000 */
        CHECK(uxer_validate_peer_block(blk_va + 0x50ULL, fake_appfw, UXER_SCOPE_MAGIC, 2u, 10u, 13u, &pi) == 0);
        h32[13] = 0x0042u; /* unaligned */
        CHECK(uxer_validate_peer_block(blk_va + 0x50ULL, fake_appfw, UXER_SCOPE_MAGIC, 2u, 10u, 13u, &pi) == 0);
        h32[13] = 0x8458u;
        h64[2]  = dp_va + 0x10ULL; /* unaligned data page */
        CHECK(uxer_validate_peer_block(blk_va + 0x50ULL, fake_appfw, UXER_SCOPE_MAGIC, 2u, 10u, 13u, &pi) == 0);
        CHECK(uxer_validate_peer_block(fake_appfw + 0x01BA44B0ULL, fake_appfw, UXER_SCOPE_MAGIC, 2u, 10u, 13u, &pi) == 0); /* stock appFw ptr */
        CHECK(uxer_validate_peer_block(0ULL, fake_appfw, UXER_SCOPE_MAGIC, 2u, 10u, 13u, &pi) == 0);

        /* Valid 64-byte DSQ2 header with non-0x40 e_avail (0x954 < 0x1000, commit 0xA00) */
        memset(synth_blk, 0, sizeof(synth_blk));
        h32[0] = UXER_DSQ_MAGIC; h32[1] = 1u; h64[1] = fake_appfw; h64[2] = dp_va;
        h32[6] = 0x0954u; h32[9] = 0x0A00u;
        CHECK(uxer_validate_peer_block(blk_va + 0x0954ULL, fake_appfw, UXER_DSQ_MAGIC, 1u, 6u, 9u, &pi) == 1);
        CHECK(pi.blk == blk_va && pi.data == dp_va && pi.e_commit == 0x0A00u);

        /* B. 2x C2/Trash (0x02030001) Activation FSM (default-ON without manual commit!) */
        reset_env();
        g_mock_sm = 3u; /* Movie LiveView */
        g_mock_sid = 0u;
        u32 ev[4] = { 0u, 0u, UXER_EV_TACT_DELETE_ON, 0u };

        /* Single tap -> 100% stock Sony passthrough! */
        g_mock_ms = 10000ULL;
        uxer_hook_iso_event(ev);
        CHECK(ev[2] == UXER_EV_TACT_DELETE_ON && g_uxer_host_data.deck_open == 0u);
        CHECK(g_uxer_host_data.c2_fsm.single_tap_cnt == 1u);

        /* Bounce < 25 ms -> rejected without clearing first-tap timestamp */
        g_mock_ms = 10015ULL;
        uxer_hook_iso_event(ev);
        CHECK(ev[2] == UXER_EV_TACT_DELETE_ON && g_uxer_host_data.deck_open == 0u);
        CHECK(g_uxer_host_data.c2_fsm.bounce_reject_cnt == 1u);

        /* Tap 2 at +350 ms exact inclusive boundary -> neutralizes 2nd tap & opens Deck! */
        g_mock_ms = 10350ULL;
        uxer_hook_iso_event(ev);
        CHECK(ev[2] == UXER_EV_NOOP_SENTINEL && g_uxer_host_data.deck_open == 1u);
        CHECK(g_uxer_host_data.deck_opens == 1u && g_uxer_host_data.deck_sel == 0u);

        /* Immediate triple-tap within 200 ms cooldown -> neutralized, does NOT close Deck! */
        g_mock_ms = 10450ULL;
        ev[2] = UXER_EV_TACT_DELETE_ON;
        uxer_hook_iso_event(ev);
        CHECK(ev[2] == UXER_EV_NOOP_SENTINEL && g_uxer_host_data.deck_open == 1u);

        /* Slow 2x C2 (> 350 ms) after closing -> does NOT open Deck! */
        g_mock_ms = 10700ULL;
        ev[2] = UXER_EV_TACT_MENU_ON;
        uxer_hook_iso_event(ev);
        CHECK(ev[2] == UXER_EV_NOOP_SENTINEL && g_uxer_host_data.deck_open == 0u);

        g_mock_ms = 11000ULL; ev[2] = UXER_EV_TACT_DELETE_ON; uxer_hook_iso_event(ev);
        CHECK(ev[2] == UXER_EV_TACT_DELETE_ON && g_uxer_host_data.deck_open == 0u);
        g_mock_ms = 11351ULL; ev[2] = UXER_EV_TACT_DELETE_ON; uxer_hook_iso_event(ev);
        CHECK(ev[2] == UXER_EV_TACT_DELETE_ON && g_uxer_host_data.deck_open == 0u);

        /* Activation Guards: REC == 1, is_clean_sid, Playback sm==4, Menu sid 0x2E1, active NATV card, Row 0 Off */
        g_mock_rec = 1u;
        g_mock_ms = 12000ULL; ev[2] = UXER_EV_TACT_DELETE_ON; uxer_hook_iso_event(ev);
        g_mock_ms = 12150ULL; ev[2] = UXER_EV_TACT_DELETE_ON; uxer_hook_iso_event(ev);
        CHECK(g_uxer_host_data.deck_open == 0u && ev[2] == UXER_EV_TACT_DELETE_ON);
        g_mock_rec = 0u;

        g_mock_sid = 2u; /* DISP=No Info clean_sid */
        g_mock_ms = 13000ULL; ev[2] = UXER_EV_TACT_DELETE_ON; uxer_hook_iso_event(ev);
        g_mock_ms = 13150ULL; ev[2] = UXER_EV_TACT_DELETE_ON; uxer_hook_iso_event(ev);
        CHECK(g_uxer_host_data.deck_open == 0u);

        g_mock_sid = 0x2E1u; /* Main Menu */
        g_mock_ms = 14000ULL; ev[2] = UXER_EV_TACT_DELETE_ON; uxer_hook_iso_event(ev);
        g_mock_ms = 14150ULL; ev[2] = UXER_EV_TACT_DELETE_ON; uxer_hook_iso_event(ev);
        CHECK(g_uxer_host_data.deck_open == 0u);

        g_mock_sid = 0u; g_mock_sm = 4u; /* Playback */
        g_mock_ms = 15000ULL; ev[2] = UXER_EV_TACT_DELETE_ON; uxer_hook_iso_event(ev);
        g_mock_ms = 15150ULL; ev[2] = UXER_EV_TACT_DELETE_ON; uxer_hook_iso_event(ev);
        CHECK(g_uxer_host_data.deck_open == 0u);
        g_mock_sm = 3u;

        /* Active NATV modal card blocks 2x C2 Deck open */
        {
            struct natv_card mc;
            natv_zero_card(&mc);
            mc.src_id = NATV_SRC_WIFI_GALLERY; mc.kind = NATV_KIND_CARD_CENTER;
            mc.flags  = NATV_F_DISMISS_MENU;
            natv_copy_str(mc.title, sizeof(mc.title), "WIFI GALLERY");
            CHECK(natv_publish_card(&g_uxer_host_data.natv, &mc) > 0u);
            g_mock_ms = 16000ULL; ev[2] = UXER_EV_TACT_DELETE_ON; uxer_hook_iso_event(ev);
            g_mock_ms = 16150ULL; ev[2] = UXER_EV_TACT_DELETE_ON; uxer_hook_iso_event(ev);
            CHECK(g_uxer_host_data.deck_open == 0u);
            CHECK(natv_clear_card(&g_uxer_host_data.natv, NATV_SRC_WIFI_GALLERY) == 1);
        }

        /* C. Re-open Deck & verify 3x2 D-pad wrap navigation + double-event debounce! */
        g_mock_ms = 17000ULL; ev[2] = UXER_EV_TACT_DELETE_ON; uxer_hook_iso_event(ev);
        g_mock_ms = 17150ULL; ev[2] = UXER_EV_TACT_DELETE_ON; uxer_hook_iso_event(ev);
        CHECK(g_uxer_host_data.deck_open == 1u && g_uxer_host_data.deck_sel == 0u);

        /* Paired TACT_RIGHT_ON + ISO_ON 1ms apart: BOTH neutralized, cursor advances ONCE (0 -> 1)! */
        g_mock_ms = 17300ULL; ev[2] = UXER_EV_TACT_RIGHT_ON; uxer_hook_iso_event(ev);
        CHECK(ev[2] == UXER_EV_NOOP_SENTINEL && g_uxer_host_data.deck_sel == 1u);
        g_mock_ms = 17301ULL; ev[2] = UXER_EV_ISO_ON; uxer_hook_iso_event(ev);
        CHECK(ev[2] == UXER_EV_NOOP_SENTINEL && g_uxer_host_data.deck_sel == 1u && g_mock_ipc_calls == 0u);

        /* Full 3x2 wrap checks: 1->2->0 (RIGHT), 0->2 (LEFT), 2->5 (DOWN), 5->2 (UP), 2->3 via DOWN+RIGHT */
        g_mock_ms = 17450ULL; ev[2] = UXER_EV_TACT_RIGHT_ON; uxer_hook_iso_event(ev);
        CHECK(g_uxer_host_data.deck_sel == 2u);
        g_mock_ms = 17600ULL; ev[2] = UXER_EV_TACT_RIGHT_ON; uxer_hook_iso_event(ev);
        CHECK(g_uxer_host_data.deck_sel == 0u);
        g_mock_ms = 17750ULL; ev[2] = UXER_EV_FUNC_DRIVE_ON; uxer_hook_iso_event(ev); /* LEFT alias */
        CHECK(ev[2] == UXER_EV_NOOP_SENTINEL && g_uxer_host_data.deck_sel == 2u);
        g_mock_ms = 17900ULL; ev[2] = UXER_EV_TACT_DOWN_ON;  uxer_hook_iso_event(ev);
        CHECK(g_uxer_host_data.deck_sel == 5u);
        g_mock_ms = 18050ULL; ev[2] = UXER_EV_TACT_UP_ON;    uxer_hook_iso_event(ev);
        CHECK(g_uxer_host_data.deck_sel == 2u);
        g_mock_ms = 18200ULL; ev[2] = UXER_EV_TACT_RIGHT_ON; uxer_hook_iso_event(ev);
        CHECK(g_uxer_host_data.deck_sel == 0u);

        /* D. Live [CTR] Dispatch for ALL 6 Tiles! */
        /* Tile 0: SCOPES -> Off -> Waveform -> EL Zone -> False Color -> Astro Red -> Off */
        const u32 exp_sc_modes[5] = { 1u, 9u, 4u, 10u, 0u };
        const u32 exp_sc_alias[5] = { 3167u, 4734u, 1542u, 4735u, 3166u };
        for (u32 i = 0u; i < 5u; i++) {
            g_mock_ms += 150ULL; ev[2] = UXER_EV_TACT_ENTER_ON; uxer_hook_iso_event(ev);
            CHECK(ev[2] == UXER_EV_NOOP_SENTINEL);
            CHECK(g_peer_scope_mode == exp_sc_modes[i] && g_peer_scope_last_alias == exp_sc_alias[i]);
        }
        /* Leave SCOPES on EL Zone (9) for visual render check */
        g_mock_ms += 150ULL; ev[2] = UXER_EV_TACT_ENTER_ON; uxer_hook_iso_event(ev); /* -> WF */
        g_mock_ms += 150ULL; ev[2] = UXER_EV_TACT_ENTER_ON; uxer_hook_iso_event(ev); /* -> EL Zone */
        CHECK(g_peer_scope_mode == 9u);

        /* Tile 1: GUIDES -> Off -> 2.39:1 -> 16:9+9:16 -> 3:2+2.39+9:16 -> 4:5 -> Off */
        g_mock_ms += 150ULL; ev[2] = UXER_EV_TACT_RIGHT_ON; uxer_hook_iso_event(ev);
        CHECK(g_uxer_host_data.deck_sel == 1u);
        const u32 exp_fg_modes[5] = { 1u, 4u, 5u, 9u, 0u };
        const u32 exp_fg_alias[5] = { 3210u, 3213u, 3214u, 3218u, 3209u };
        for (u32 i = 0u; i < 5u; i++) {
            g_mock_ms += 150ULL; ev[2] = UXER_EV_TACT_ENTER_ON; uxer_hook_iso_event(ev);
            CHECK(g_peer_guide_mode == exp_fg_modes[i] && g_peer_guide_last_alias == exp_fg_alias[i]);
        }
        g_mock_ms += 150ULL; ev[2] = UXER_EV_TACT_ENTER_ON; uxer_hook_iso_event(ev); /* -> 2.39:1 */
        CHECK(g_peer_guide_mode == 1u);

        /* Tile 2: DE-SQUEEZE -> Off -> 1.33x -> 1.5x -> 1.8x -> 2.0x -> Off */
        g_mock_ms += 150ULL; ev[2] = UXER_EV_TACT_RIGHT_ON; uxer_hook_iso_event(ev);
        CHECK(g_uxer_host_data.deck_sel == 2u);
        const u32 exp_dq_modes[5] = { 1u, 2u, 4u, 5u, 0u };
        const u32 exp_dq_alias[5] = { 3164u, 3165u, 1550u, 1549u, 3163u };
        for (u32 i = 0u; i < 5u; i++) {
            g_mock_ms += 150ULL; ev[2] = UXER_EV_TACT_ENTER_ON; uxer_hook_iso_event(ev);
            CHECK(g_peer_dsq_ratio == exp_dq_modes[i] && g_peer_dsq_last_alias == exp_dq_alias[i]);
        }
        g_mock_ms += 150ULL; ev[2] = UXER_EV_TACT_ENTER_ON; uxer_hook_iso_event(ev); /* 1.33x */
        g_mock_ms += 150ULL; ev[2] = UXER_EV_TACT_ENTER_ON; uxer_hook_iso_event(ev); /* 1.5x */
        CHECK(g_peer_dsq_ratio == 2u);

        /* Tile 3: FILM LOOK -> cycle all 10 rows (0->1..9->0), verifying NATV_SRC_RECIPE strip stays cleared! */
        g_mock_ms += 150ULL; ev[2] = UXER_EV_TACT_RIGHT_ON; uxer_hook_iso_event(ev); /* 2->0 */
        g_mock_ms += 150ULL; ev[2] = UXER_EV_TACT_DOWN_ON;  uxer_hook_iso_event(ev); /* 0->3 */
        CHECK(g_uxer_host_data.deck_sel == 3u);
        for (u32 i = 1u; i <= 10u; i++) {
            u32 exp_r = (i == 10u) ? 0u : i;
            g_mock_ms += 150ULL; ev[2] = UXER_EV_TACT_ENTER_ON; uxer_hook_iso_event(ev);
            CHECK(g_peer_film_row == exp_r && g_peer_film_last_alias == (3244u + exp_r));
            CHECK(g_uxer_host_data.deck_open == 1u);
            CHECK(g_uxer_host_data.natv.card.seq == 0u); /* Redundant strip cleared while Deck open! */
        }
        /* Set to Portra 400 (row 2) and render 640x480 RGBA4444 + 1024x768 ABGR8888 previews */
        g_mock_ms += 150ULL; ev[2] = UXER_EV_TACT_ENTER_ON; uxer_hook_iso_event(ev); /* row 1 */
        g_mock_ms += 150ULL; ev[2] = UXER_EV_TACT_ENTER_ON; uxer_hook_iso_event(ev); /* row 2: Portra 400 */
        CHECK(g_peer_film_row == 2u);

        CHECK(uxer_render_offbitmap(NULL, 0u, 0u, 0u, 0u, 3u) == 1u);
        memset(fb16, 0, sizeof(fb16));
        /* Top Sony bar pixel (y=10) and bottom exposure bar pixel (y=460) MUST stay 0 (zero overlap!) */
        CHECK(uxer_render_offbitmap(fb16, 640u, 480u, 640u, 1u, 3u) == 1u);
        CHECK(count_nonzero_u16(fb16, 640u * 480u) > 95000u);
        CHECK(fb16[10u * 640u + 320u] == 0u && fb16[460u * 640u + 320u] == 0u);
        /* Verify warm-gold focus border rendered inside selected tile 3 */
        {
            u32 gold_cnt = 0u;
            for (u32 i = 0u; i < 640u * 480u; i++) if (fb16[i] == UXER_C_NATV_GOLD) gold_cnt++;
            CHECK(gold_cnt > 1200u);
        }
        /* Verify 1024x768 EVF ABGR8888 (fmt=2) in Stills mode (sm=2) */
        g_mock_sm = 2u; g_mock_sid = 1u;
        memset(fb32, 0, sizeof(fb32));
        CHECK(uxer_render_offbitmap(fb32, 1024u, 768u, 1024u, 2u, 2u) == 1u);
        CHECK(count_nonzero_u32(fb32, 1024u * 768u) > 380000u);
        g_mock_sm = 3u; g_mock_sid = 0u;

        /* Tile 4: SLATE -> closes Deck & launches Interactive Digital Slate NATV Card! */
        g_mock_ms += 150ULL; ev[2] = UXER_EV_TACT_RIGHT_ON; uxer_hook_iso_event(ev); /* 3->4 */
        CHECK(g_uxer_host_data.deck_sel == 4u);
        g_mock_ms += 150ULL; ev[2] = UXER_EV_TACT_ENTER_ON; uxer_hook_iso_event(ev);
        CHECK(g_uxer_host_data.deck_open == 0u);
        CHECK(g_uxer_host_data.natv.card.seq > 0u);
        CHECK(g_uxer_host_data.natv.card.src_id == NATV_SRC_SLATE);
        CHECK(g_uxer_host_data.natv.card.kind == NATV_KIND_CARD_CENTER);
        CHECK((g_uxer_host_data.natv.card.flags & (NATV_F_CAPTURE_CENTER | NATV_F_CAPTURE_LR | NATV_F_DISMISS_MENU)) ==
              (NATV_F_CAPTURE_CENTER | NATV_F_CAPTURE_LR | NATV_F_DISMISS_MENU));
        CHECK(strstr((const char *)g_uxer_host_data.natv.card.line1, "ROLL R02 * SC 05 * TK 03") != NULL);
        /* Opening held CENTER must NOT immediately trigger Clap on Slate Card! */
        {
            u32 aseq_s = g_uxer_host_data.natv.action_seq;
            g_mock_hw_keys = UXER_KM_CENTER;
            g_mock_ms += 150ULL;
            CHECK(uxer_render_offbitmap(fb16, 640u, 480u, 640u, 1u, 3u) == 1u);
            CHECK(natv_poll_action(&g_uxer_host_data.natv, NATV_SRC_SLATE, &aseq_s) == NATV_KEY_NONE);
            g_mock_hw_keys = 0u;
        }
        /* Dismiss Slate card via MENU */
        g_mock_ms += 150ULL; ev[2] = UXER_EV_TACT_MENU_ON; uxer_hook_iso_event(ev);
        CHECK(g_uxer_host_data.natv.card.seq == 0u);

        /* Tile 5: CLEAN GLASS -> toggle ON closes Deck & sets swipe_mute=1, clear_ticks=2;
         *         re-open Deck IN Clean Glass -> toggle OFF restores HUD (swipe_mute=0, clear_ticks=2)! */
        g_mock_ms += 500ULL; ev[2] = UXER_EV_TACT_DELETE_ON; uxer_hook_iso_event(ev);
        g_mock_ms += 150ULL; ev[2] = UXER_EV_TACT_DELETE_ON; uxer_hook_iso_event(ev);
        CHECK(g_uxer_host_data.deck_open == 1u);
        g_mock_ms += 150ULL; ev[2] = UXER_EV_TACT_RIGHT_ON; uxer_hook_iso_event(ev); /* 4->5 */
        CHECK(g_uxer_host_data.deck_sel == 5u);
        g_mock_ms += 150ULL; ev[2] = UXER_EV_TACT_ENTER_ON; uxer_hook_iso_event(ev);
        CHECK(g_mock_swipe_mute == 1u && g_peer_clean_clear_ticks == 2u && g_uxer_host_data.deck_open == 0u);
        /* Re-open Command Deck directly over Clean Glass! */
        g_mock_ms += 500ULL; ev[2] = UXER_EV_TACT_DELETE_ON; uxer_hook_iso_event(ev);
        g_mock_ms += 150ULL; ev[2] = UXER_EV_TACT_DELETE_ON; uxer_hook_iso_event(ev);
        CHECK(g_uxer_host_data.deck_open == 1u && uxer_render_offbitmap(NULL, 0u, 0u, 0u, 0u, 3u) == 1u);
        g_mock_ms += 150ULL; ev[2] = UXER_EV_TACT_ENTER_ON; uxer_hook_iso_event(ev);
        CHECK(g_mock_swipe_mute == 0u && g_peer_clean_clear_ticks == 2u && g_uxer_host_data.deck_open == 1u);

        /* E. Fail-Closed Unloaded Peers: all 6 unloaded -> "UNLOADED" renders cleanly, 0 commits, 0 crashes! */
        g_peer_scope_loaded = 0; g_peer_guide_loaded = 0; g_peer_dsq_loaded = 0;
        g_peer_film_loaded  = 0; g_peer_slate_loaded = 0; g_peer_clean_loaded = 0;
        u32 act_before = g_uxer_host_data.deck_actions;
        for (u32 ti = 0u; ti < UXER_DECK_NTILES; ti++) {
            g_uxer_host_data.deck_sel = ti;
            g_mock_ms += 150ULL; ev[2] = UXER_EV_TACT_ENTER_ON; uxer_hook_iso_event(ev);
        }
        CHECK(g_uxer_host_data.deck_actions == act_before && g_uxer_host_data.deck_open == 1u);
        CHECK(g_uxer_host_data.natv.card.seq == 0u);
        memset(fb16, 0, sizeof(fb16));
        CHECK(uxer_render_offbitmap(fb16, 640u, 480u, 640u, 1u, 3u) == 1u);
        CHECK(count_nonzero_u16(fb16, 640u * 480u) > 95000u);

        /* F. Auto-Close Guards: REC==1, non-LV SID, DISP=No Info clean_sid, Row 0 Off, and 2x C2 toggle-close! */
        /* While EL Zone (scope_mode=9) + Portra REC pill are active, REC closes Deck while keeping legend/pill live! */
        g_mock_rec = 1u;
        CHECK(uxer_render_offbitmap(NULL, 0u, 0u, 0u, 0u, 3u) == 1u);
        CHECK(g_uxer_host_data.deck_open == 0u);
        /* With scope_mode=0 & no pills, REC auto-closes Deck cleanly to 0u! */
        g_mock_scope_mode = 0u;
        CHECK(natv_clear_pill(&g_uxer_host_data.natv, NATV_SRC_RECIPE) == 1);
        g_uxer_host_data.deck_open = 1u;
        CHECK(uxer_render_offbitmap(NULL, 0u, 0u, 0u, 0u, 3u) == 0u);
        CHECK(g_uxer_host_data.deck_open == 0u);
        g_mock_rec = 0u;

        /* 2x C2 while Deck open cleanly toggles Deck closed! */
        g_uxer_host_data.deck_open = 1u;
        g_mock_ms += 500ULL; ev[2] = UXER_EV_TACT_DELETE_ON; uxer_hook_iso_event(ev);
        CHECK(ev[2] == UXER_EV_NOOP_SENTINEL && g_uxer_host_data.deck_open == 1u);
        g_mock_ms += 150ULL; ev[2] = UXER_EV_TACT_DELETE_ON; uxer_hook_iso_event(ev);
        CHECK(ev[2] == UXER_EV_NOOP_SENTINEL && g_uxer_host_data.deck_open == 0u);

        g_uxer_host_data.deck_open = 1u;
        g_mock_sid = 0x2E1u; /* Main Menu */
        CHECK(uxer_render_offbitmap(NULL, 0u, 0u, 0u, 0u, 3u) == 0u);
        CHECK(g_uxer_host_data.deck_open == 0u);
        g_mock_sid = 0u;

        g_uxer_host_data.deck_open = 1u;
        g_mock_sid = 2u; /* DISP=No Info */
        CHECK(uxer_render_offbitmap(NULL, 0u, 0u, 0u, 0u, 3u) == 0u);
        CHECK(g_uxer_host_data.deck_open == 0u);
        g_mock_sid = 0u;

        g_uxer_host_data.deck_open = 1u;
        CHECK(uxer_render_offbitmap(NULL, 0u, 0u, 0u, 0u, 4u) == 0u); /* Playback */
        CHECK(g_uxer_host_data.deck_open == 0u);

        g_uxer_host_data.deck_open = 1u;
        CHECK(uxer_commit(UXER_ALIASES[0]) == 1u); /* Row 0 "Off" closes Deck & disables 2x C2 */
        CHECK(g_uxer_host_data.deck_open == 0u);
        g_mock_ms += 500ULL; ev[2] = UXER_EV_TACT_DELETE_ON; uxer_hook_iso_event(ev);
        g_mock_ms += 150ULL; ev[2] = UXER_EV_TACT_DELETE_ON; uxer_hook_iso_event(ev);
        CHECK(g_uxer_host_data.deck_open == 0u && ev[2] == UXER_EV_TACT_DELETE_ON);
    }

    /* 7. Shutdown flag (L38 putback) instantly silences all 3 hooks */
    g_uxer_host_data.shutdown = 1u;
    CHECK(uxer_hook_get_item_icon(0x009Au) == 0u);
    CHECK(uxer_render_offbitmap(NULL, 0u, 0u, 0u, 0u, 2u) == 0u);
    CHECK(uxer_render_offbitmap(NULL, 0u, 0u, 0u, 0u, 4u) == 0u);

#if defined(__aarch64__) && defined(__linux__) && defined(UXER_HAS_CAVE_BYTES)
    CHECK(run_real_aarch64_cave_exec_test() == 0);
    printf("REAL AArch64 CAVE EXEC VERIFIED (tramp_get_item_icon + tramp_iso_event)!\n");
#endif

    printf("ALL %u UNIT ASSERTIONS PASSED!\n", g_asserts);
    return 0;
}
