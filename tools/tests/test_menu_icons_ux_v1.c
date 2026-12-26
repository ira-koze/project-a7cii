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
static u32 g_mock_scope_on   = 0u;
static u32 g_mock_swipe_mute = 0u;
static u32 g_mock_toasts     = 0u;
static u32 g_mock_toast_prio = 99u;
static char g_mock_toast_txt[64];
static u32 g_mock_redraws    = 0u;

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
u32  host_peer_scope_active(void) { return g_mock_scope_on; }
u32  host_peer_swipe_mute(void) { return g_mock_swipe_mute; }
void host_post_toast(u32 prio, u32 accent, u32 dur_ms, const char *msg) {
    (void)accent; (void)dur_ms;
    g_mock_toasts++;
    g_mock_toast_prio = prio;
    strncpy(g_mock_toast_txt, msg ? msg : "", sizeof(g_mock_toast_txt) - 1u);
    g_mock_toast_txt[sizeof(g_mock_toast_txt) - 1u] = '\0';
}
void host_request_redraw(void) { g_mock_redraws++; }
void host_ensure_labels(void)  { g_uxer_host_data.label = 1u; }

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
    g_mock_scope_on   = 0u;
    g_mock_swipe_mute = 0u;
    g_mock_toasts     = 0u;
    g_mock_toast_prio = 99u;
    g_mock_toast_txt[0] = '\0';
    g_mock_redraws    = 0u;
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

    /* 2. Bespoke Cinema Lab Icon Mapper (all 43 curated 70x60 icons keyed by exact Ver. 2.01 MID!) */
    CHECK(UXER_N_ICON_ENTRIES == 43u);
    CHECK(uxer_hook_get_item_icon(0x0415u) == 0x020023A3u); /* Cinema Scopes (didx=0x0422 -> mid=0x0415: Scope Curve) */
    CHECK(uxer_hook_get_item_icon(0x0415u) != 0x02000F8Du); /* Never Zebra 3-diagonal-lines box! */
    CHECK(uxer_hook_get_item_icon(0x0297u) == 0x02002F80u); /* Bad-Pixel DDX (didx=0x02A3 -> mid=0x0297) */
    CHECK(uxer_hook_get_item_icon(0x016Fu) == 0x0200483Au); /* Camera Arcade (didx=0x0172 -> mid=0x016F) */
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
    g_mock_scope_on = 1u;
    CHECK(uxer_render_offbitmap(NULL, 0u, 0u, 0u, 0u, 2u) == 0u);
    g_mock_scope_on = 0u;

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
