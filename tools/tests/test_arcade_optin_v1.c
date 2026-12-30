/*
 * test_arcade_optin_v1.c — Exhaustive Host x86_64 & WSL2 QEMU AArch64 Unit + Fuzz Suite
 *                          for `arcade_optin_c2_v1` (Opt-In Camera Arcade, Levels 36/37/38)
 *
 * Compiles identically with `-O2 -Wall -Wextra -Werror` on Host x86_64 & Cortex-A53 AArch64!
 */
#define HOST_TEST 1
#define UXMB_HOST_HOOK 1

#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>

#include "arcade_optin_core.h"
#include "ux_toast_bus.h"

/* Host mock state for arcade_optin_block.c */
static struct ux_toast_bus g_mock_bus;
static ar_u32 g_mock_sm       = 2u;
static ar_u32 g_mock_rec      = 0u;
static ar_u32 g_mock_sid      = 0u;
static ar_u32 g_mock_redraws  = 0u;
static ar_u32 g_mock_spawns   = 0u;
static ar_u32 g_mock_toasts   = 0u;
static char g_last_toast[64];
static arcade_input_t g_mock_inp;
static int g_mock_allocs   = 0;
static int g_mock_frees    = 0;
static ar_u32 g_mock_cp_hidden     = 0u;
static ar_u32 g_mock_cp_orig       = 0u;
static ar_u32 g_mock_cp_hide_calls = 0u;
static ar_u32 g_mock_cp_show_calls = 0u;
static ar_u32 g_mock_silent        = AR_SILENT_OFF;
static ar_u32 g_mock_asig          = AR_ASIG_ON;
static ar_u32 g_mock_sfx_calls     = 0u;
static ar_u32 g_mock_last_sfx_kind = 0u;
static ar_u32 g_mock_touch_orient  = 0u;
static ar_u32 g_mock_mon_flip      = 0u;
static ar_u32 g_mock_touch_sup     = 0u;
static ar_u32 g_mock_touch_prep_calls = 0u;

volatile struct ux_toast_bus *ux_host_get_bus(ux_u64 appfw_base) {
    (void)appfw_base;
    return &g_mock_bus;
}

#include "arcade_optin_block.c"
#ifdef ARCD_HAS_CAVE_BYTES
#include "arcade_optin_cave_bytes.h"
#endif
#if defined(__aarch64__) && defined(__linux__) && defined(ARCD_HAS_CAVE_BYTES)
#include <sys/mman.h>
#endif

struct arcade_data g_arcade_host_data __attribute__((aligned(4096)));

u32  arcade_host_sysmode(void)       { return g_mock_sm; }
u32  arcade_host_rec_active(void)    { return g_mock_rec; }
u32  arcade_host_active_sid(void)    { return g_mock_sid; }
void arcade_host_sleep_ms(u32 ms)    { (void)ms; }
void arcade_host_request_redraw(void){ g_mock_redraws++; }
void arcade_host_read_input(arcade_input_t *out) { *out = g_mock_inp; }
arcade_scratch_t *arcade_host_scratch_alloc(void) {
    g_mock_allocs++;
    return (arcade_scratch_t *)calloc(1u, sizeof(arcade_scratch_t));
}
void arcade_host_scratch_free(arcade_scratch_t *sc) {
    if (sc) { g_mock_frees++; free(sc); }
}
void arcade_host_emit_toast(const char *msg, u32 prio, u32 accent, u32 dur_ms) {
    (void)prio; (void)accent; (void)dur_ms;
    g_mock_toasts++;
    snprintf(g_last_toast, sizeof(g_last_toast), "%s", msg ? msg : "");
}
int arcade_host_spawn_worker(void) {
    g_mock_spawns++;
    return 1;
}
u32 arcade_host_label_make(void) {
    g_arcade_host_data.label_id = 0x01000041u;
    return 1u;
}
u32 arcade_host_cp_widget_orig(void) {
    return g_mock_cp_orig;
}
void arcade_host_set_cp_widget_hidden(u32 hide) {
    g_mock_cp_hidden = hide ? 1u : 0u;
    if (hide) g_mock_cp_hide_calls++;
    else      g_mock_cp_show_calls++;
}
u32 arcade_host_silent_mode(void) { return g_mock_silent; }
u32 arcade_host_audio_sig(void)   { return g_mock_asig; }
int arcade_host_play_sfx(u32 kind_id) {
    g_mock_sfx_calls++;
    g_mock_last_sfx_kind = kind_id;
    return 1;
}
u32 arcade_host_touch_orient(void) { return g_mock_touch_orient; }
u32 arcade_host_mon_flip(void)     { return g_mock_mon_flip; }
u32 arcade_host_touch_prep(void *mgr, u32 key_id, const void *raw_pkt) {
    (void)mgr; (void)key_id; (void)raw_pkt;
    g_mock_touch_prep_calls++;
    return g_mock_touch_sup;
}

static int g_asserts = 0;
#define CHECK(cond) do { \
    g_asserts++; \
    if (!(cond)) { \
        fprintf(stderr, "FAIL line %d: %s\n", __LINE__, #cond); \
        return 1; \
    } \
} while (0)

/* Canary-guarded framebuffer helper (detects ANY out-of-bounds pixel write!) */
#define FB_CANARY_PX 1024u
static u16 *alloc_fb16(u32 w, u32 h, u16 fill) {
    u32 total = w * h + 2u * FB_CANARY_PX;
    u16 *raw = (u16 *)malloc(total * sizeof(u16));
    if (!raw) return NULL;
    for (u32 i = 0u; i < FB_CANARY_PX; i++) {
        raw[i] = 0xBEEFu;
        raw[FB_CANARY_PX + w * h + i] = 0xBEEFu;
    }
    for (u32 i = 0u; i < w * h; i++) raw[FB_CANARY_PX + i] = fill;
    return raw + FB_CANARY_PX;
}
static int check_fb16_canary(const u16 *fb, u32 w, u32 h) {
    const u16 *raw = fb - FB_CANARY_PX;
    for (u32 i = 0u; i < FB_CANARY_PX; i++) {
        if (raw[i] != 0xBEEFu || raw[FB_CANARY_PX + w * h + i] != 0xBEEFu) return 0;
    }
    return 1;
}
static void free_fb16(u16 *fb) { free(fb - FB_CANARY_PX); }

static u32 *alloc_fb32(u32 w, u32 h, u32 fill) {
    u32 total = w * h + 2u * FB_CANARY_PX;
    u32 *raw = (u32 *)malloc(total * sizeof(u32));
    if (!raw) return NULL;
    for (u32 i = 0u; i < FB_CANARY_PX; i++) {
        raw[i] = 0xCAFEBABEu;
        raw[FB_CANARY_PX + w * h + i] = 0xCAFEBABEu;
    }
    for (u32 i = 0u; i < w * h; i++) raw[FB_CANARY_PX + i] = fill;
    return raw + FB_CANARY_PX;
}
static int check_fb32_canary(const u32 *fb, u32 w, u32 h) {
    const u32 *raw = fb - FB_CANARY_PX;
    for (u32 i = 0u; i < FB_CANARY_PX; i++) {
        if (raw[i] != 0xCAFEBABEu || raw[FB_CANARY_PX + w * h + i] != 0xCAFEBABEu) return 0;
    }
    return 1;
}
static void free_fb32(u32 *fb) { free(fb - FB_CANARY_PX); }

static void reset_host_env(void) {
    memset(&g_arcade_host_data, 0, sizeof(g_arcade_host_data));
    memset(&g_mock_bus, 0, sizeof(g_mock_bus));
    memset(&g_mock_inp, 0, sizeof(g_mock_inp));
    g_mock_sm = 2u;
    g_mock_rec = 0u;
    g_mock_sid = 0u;
    g_mock_redraws = 0u;
    g_mock_spawns = 0u;
    g_mock_toasts = 0u;
    g_last_toast[0] = '\0';
    g_mock_cp_hidden = 0u;
    g_mock_cp_orig = 0u;
    g_mock_cp_hide_calls = 0u;
    g_mock_cp_show_calls = 0u;
    g_mock_silent        = AR_SILENT_OFF;
    g_mock_asig          = AR_ASIG_ON;
    g_mock_sfx_calls     = 0u;
    g_mock_last_sfx_kind = 0u;
    g_mock_touch_orient  = 0u;
    g_mock_mon_flip      = 0u;
    g_mock_touch_sup     = 0u;
    g_mock_touch_prep_calls = 0u;
}

/* =========================================================================
 * Test 1: Authentic 1993 E1M1 DOOM Engine — Trig, DDA, 5 Textures, Parting
 *         Blast Doors, Z-Buffer Clipping, AI/Fireballs, Pickups, STBAR, Automap
 * ========================================================================= */
static int test_doom_raycaster_exhaustive(void) {
    /* 1a. Verify Q12 trig unit-circle identity across all 1,024 angles */
    for (u32 a = 0u; a < 1024u; a++) {
        i32 s = ar_sin1024_q12(a);
        i32 c = ar_cos1024_q12(a);
        CHECK(s >= -4096 && s <= 4096);
        CHECK(c >= -4096 && c <= 4096);
        i64 r2 = (i64)s * (i64)s + (i64)c * (i64)c;
        CHECK(r2 >= 16550000LL && r2 <= 16900000LL);
    }

    /* 1b. Exhaustive zero-div-by-zero & hit accuracy across ALL open cells x 256 angles */
    u32 rays_cast = 0u;
    for (u32 my = 1u; my < AR_MAP_H - 1u; my++) {
        for (u32 mx = 1u; mx < AR_MAP_W - 1u; mx++) {
            if (k_ar_doom_map[my][mx] != 0u) continue;
            i32 px = (i32)mx * AR_Q12 + (AR_Q12 >> 1);
            i32 py = (i32)my * AR_Q12 + (AR_Q12 >> 1);
            for (u32 a = 0u; a < 1024u; a += 4u) {
                ar_ray_hit_t rh;
                ar_doom_cast_ray(px, py, ar_cos1024_q12(a), ar_sin1024_q12(a), &rh);
                CHECK(rh.hit == 1u);
                CHECK(rh.perp_q12 >= 64u && rh.perp_q12 <= 0x00400000u);
                CHECK(rh.wall_type >= 1u && rh.wall_type <= 5u);
                CHECK(rh.tex_u < 16u);
                CHECK(rh.side <= 1u);
                rays_cast++;
            }
        }
    }
    CHECK(rays_cast > 30000u);

    /* 1c. Exact cardinal ray checks covering all 5 E1M1 wall types + degenerate (0,0) guard */
    {
        ar_ray_hit_t rh;
        /* (1.5, 6.5) looking West (-X) -> STARTAN wall at x=1.0, dist=0.5 (2048) */
        ar_doom_cast_ray(6144, 26624, -4096, 0, &rh);
        CHECK(rh.hit == 1u && rh.side == 0u && rh.wall_type == AR_WALL_STARTAN);
        CHECK(rh.perp_q12 >= 2000u && rh.perp_q12 <= 2100u);

        /* (7.5, 2.5) looking North (-Y) -> Stone Brick at y=1.0, dist=1.5 (6144) */
        ar_doom_cast_ray(30720, 10240, 0, -4096, &rh);
        CHECK(rh.hit == 1u && rh.side == 1u && rh.wall_type == AR_WALL_STONE);
        CHECK(rh.perp_q12 >= 6050u && rh.perp_q12 <= 6250u);

        /* (5.5, 8.5) looking South (+Y) -> Computer Terminal at y=9.0, dist=0.5 (2048) */
        ar_doom_cast_ray(22528, 34816, 0, 4096, &rh);
        CHECK(rh.hit == 1u && rh.side == 1u && rh.wall_type == AR_WALL_COMPUTER);
        CHECK(rh.perp_q12 >= 2000u && rh.perp_q12 <= 2100u);

        /* (2.5, 7.5) looking East (+X) -> Recessed closed Blast Door at x=8.5, dist=6.0 (24576) */
        ar_doom_cast_ray(10240, 30720, 4096, 0, &rh);
        CHECK(rh.hit == 1u && rh.side == 0u && rh.wall_type == AR_WALL_DOOR);
        CHECK(rh.perp_q12 >= 24400u && rh.perp_q12 <= 24750u);

        /* (13.5, 12.5) looking East (+X) -> Glowing Exit Switch at x=14.0, dist=0.5 (2048) */
        ar_doom_cast_ray(55296, 51200, 4096, 0, &rh);
        CHECK(rh.hit == 1u && rh.side == 0u && rh.wall_type == AR_WALL_EXIT);
        CHECK(rh.perp_q12 >= 2000u && rh.perp_q12 <= 2100u);

        /* Degenerate (0, 0) ray vector must NOT divide by zero */
        ar_doom_cast_ray(10240, 30720, 0, 0, &rh);
        CHECK(rh.perp_q12 >= 64u);
    }

    /* 1d. Verify all 5 textures produce rich distinct non-uniform texels + emissive glow */
    for (u8 wt = 1u; wt <= 5u; wt++) {
        u16 first_px = ar_doom_wall_texel_ex(wt, 0u, 0u, 15u, 0u, 0u, 0u);
        u32 changes = 0u;
        for (u8 v = 0u; v < 16u; v++) {
            for (u8 u = 0u; u < 16u; u++) {
                u16 px = ar_doom_wall_texel_ex(wt, u, v, 15u, 0u, 0u, 0u);
                CHECK((px & 0xFu) == 0xFu);
                if (px != first_px) changes++;
            }
        }
        CHECK(changes > 120u);
    }
    /* Door LED shifts from red-amber (closed) to emerald (opening) */
    CHECK(ar_doom_wall_texel_ex(AR_WALL_DOOR, 6u, 7u, 8u, 0u, 0u, 0u) !=
          ar_doom_wall_texel_ex(AR_WALL_DOOR, 6u, 7u, 8u, 1u, 0u, 0u));
    /* Exit switch shifts from fiery orange-red to emerald when activated */
    CHECK(ar_doom_wall_texel_ex(AR_WALL_EXIT, 7u, 7u, 8u, 0u, 0u, 0u) !=
          ar_doom_wall_texel_ex(AR_WALL_EXIT, 7u, 7u, 8u, 0u, 1u, 0u));

    /* 1e. Sliding Blast Door opening (manual USE + smooth slide + ray passthrough + walkability) */
    arcade_scratch_t sc;
    memset(&sc, 0, sizeof(sc));
    arcade_scratch_init_mode(&sc, ARCADE_MODE_DOOM3D);
    CHECK(sc.doom.enemies_left == AR_DOOM_MAX_ENEMIES);
    CHECK(sc.doom.hp == 100u && sc.doom.armor == 25u && sc.doom.ammo == 16u && sc.doom.wave == 1u);

    /* Stand right in front of Door 0 (8, 7) at (6.7, 7.5) facing East */
    sc.doom.px_q12 = 6 * AR_Q12 + 2800;
    sc.doom.py_q12 = 7 * AR_Q12 + 2048;
    sc.doom.ang10  = 0u;
    CHECK(ar_doom_can_stand_ex(&sc.doom, 8 * AR_Q12 + 2048, 7 * AR_Q12 + 2048) == 0u);

    arcade_input_t inp;
    memset(&inp, 0, sizeof(inp));
    inp.pressed = AR_BTN_USE;
    arcade_scratch_step(&sc, ARCADE_MODE_DOOM3D, &inp);
    CHECK(sc.doom.doors[0].state == AR_DOOR_OPENING);
    CHECK(sc.doom.sfx_pending == AR_SFX_DOOR);

    memset(&inp, 0, sizeof(inp));
    for (u32 t = 0u; t < 16u; t++) arcade_scratch_step(&sc, ARCADE_MODE_DOOM3D, &inp);
    CHECK(sc.doom.doors[0].state == AR_DOOR_OPEN && sc.doom.doors[0].open_q8 == 255u);
    CHECK(ar_doom_can_stand_ex(&sc.doom, 8 * AR_Q12 + 2048, 7 * AR_Q12 + 2048) == 1u);

    /* Ray from (2.5, 7.5) looking East now passes through open Door 0 all the way to x=15! */
    {
        ar_ray_hit_t rh;
        ar_doom_cast_ray_ex(&sc.doom, 10240, 30720, 4096, 0, 0u, &rh);
        CHECK(rh.wall_type == AR_WALL_STARTAN && rh.perp_q12 > 45000u);
    }

    /* 1f. Real Z-Buffer Sprite Clipping Proof behind closed vs open Blast Door! */
    {
        arcade_scratch_t sc_z;
        memset(&sc_z, 0, sizeof(sc_z));
        arcade_scratch_init_mode(&sc_z, ARCADE_MODE_DOOM3D);
        /* Hide all pickups & enemies except Enemy 0 placed directly behind Door 0 at (9.5, 7.5) */
        for (u32 i = 0u; i < AR_DOOM_MAX_PICKUPS; i++) sc_z.doom.pickups[i].active = 0u;
        for (u32 i = 0u; i < AR_DOOM_MAX_ENEMIES; i++) {
            sc_z.doom.enemies[i].x_q12 = 1 * AR_Q12 + 2048;
            sc_z.doom.enemies[i].y_q12 = 1 * AR_Q12 + 2048;
        }
        sc_z.doom.px_q12 = 6 * AR_Q12 + 2048;
        sc_z.doom.py_q12 = 7 * AR_Q12 + 2048;
        sc_z.doom.ang10  = 0u;
        sc_z.doom.doors[0].state   = AR_DOOR_CLOSED;
        sc_z.doom.doors[0].open_q8 = 0u;

        u16 *fbA = alloc_fb16(640u, 480u, 0x0000u);
        u16 *fbB = alloc_fb16(640u, 480u, 0x0000u);
        CHECK(fbA != NULL && fbB != NULL);

        /* Render without Imp behind door */
        CHECK(arcade_scratch_render(&sc_z, ARCADE_MODE_DOOM3D, fbA, 640u, 480u, 640u, 1u) == 1u);
        /* Place Imp directly behind closed Blast Door (8, 7) at (9.5, 7.5) -> MUST clip 100%! */
        sc_z.doom.enemies[0].x_q12 = 9 * AR_Q12 + 2048;
        sc_z.doom.enemies[0].y_q12 = 7 * AR_Q12 + 2048;
        sc_z.doom.enemies[0].alive = 1u;
        CHECK(arcade_scratch_render(&sc_z, ARCADE_MODE_DOOM3D, fbB, 640u, 480u, 640u, 1u) == 1u);
        CHECK(memcmp(fbA, fbB, 640u * 416u * sizeof(u16)) == 0); /* 0 pixels leaked through door! */

        /* Now open Door 0 -> Imp MUST render visibly in front of East wall! */
        sc_z.doom.doors[0].open_q8 = 255u;
        sc_z.doom.doors[0].state   = AR_DOOR_OPEN;
        CHECK(arcade_scratch_render(&sc_z, ARCADE_MODE_DOOM3D, fbB, 640u, 480u, 640u, 1u) == 1u);
        sc_z.doom.enemies[0].x_q12 = 1 * AR_Q12 + 2048;
        sc_z.doom.enemies[0].y_q12 = 1 * AR_Q12 + 2048;
        CHECK(arcade_scratch_render(&sc_z, ARCADE_MODE_DOOM3D, fbA, 640u, 480u, 640u, 1u) == 1u);
        u32 diff_px = 0u;
        for (u32 i = 0u; i < 640u * 416u; i++) if (fbA[i] != fbB[i]) diff_px++;
        CHECK(diff_px > 400u); /* Visible Imp billboard pixels through open doorway! */
        CHECK(check_fb16_canary(fbA, 640u, 480u) == 1 && check_fb16_canary(fbB, 640u, 480u) == 1);
        free_fb16(fbA);
        free_fb16(fbB);
    }

    /* 1g. Wall-clip bounds safety across 400 chaotic movement/strafe/turn steps */
    arcade_scratch_init_mode(&sc, ARCADE_MODE_DOOM3D);
    memset(&inp, 0, sizeof(inp));
    inp.held = AR_BTN_UP;
    for (u32 t = 0u; t < 400u; t++) {
        inp.wheel_step = ((t % 37u) == 0u) ? 2 : 0;
        inp.held = AR_BTN_UP | (((t & 31u) < 8u) ? AR_BTN_STRAFE_L : 0u);
        arcade_scratch_step(&sc, ARCADE_MODE_DOOM3D, &inp);
        CHECK(ar_doom_can_stand_ex(&sc.doom, sc.doom.px_q12, sc.doom.py_q12) == 1u);
    }

    /* 1h. Combat: Shotgun kill + Ammo depletion Pistol backup + Imp Fireball + Armor + Pickups + Doomguy Faces */
    arcade_scratch_init_mode(&sc, ARCADE_MODE_DOOM3D);
    /* Stand facing Imp #0 directly at close range (1.5 tiles West) */
    sc.doom.px_q12 = sc.doom.enemies[0].x_q12 - 6144;
    sc.doom.py_q12 = sc.doom.enemies[0].y_q12;
    sc.doom.ang10  = 0u;
    sc.doom.enemies[0].cooldown = 200u;
    memset(&inp, 0, sizeof(inp));
    inp.pressed = AR_BTN_ACTION;
    arcade_scratch_step(&sc, ARCADE_MODE_DOOM3D, &inp);
    CHECK(sc.doom.ammo == 15u && sc.doom.fire_ticks == 14u && sc.doom.flash_ticks == 4u);
    CHECK(sc.doom.enemies[0].hp == 1u && sc.doom.enemies[0].hurt_ticks == 5u);
    CHECK(sc.doom.sfx_pending == AR_SFX_SHOT);

    /* Wait out fire cooldown and finish Imp #0 -> kills==1, SFX_KILL! */
    memset(&inp, 0, sizeof(inp));
    for (u32 t = 0u; t < 15u; t++) arcade_scratch_step(&sc, ARCADE_MODE_DOOM3D, &inp);
    inp.pressed = AR_BTN_ACTION;
    arcade_scratch_step(&sc, ARCADE_MODE_DOOM3D, &inp);
    CHECK(sc.doom.enemies[0].alive == 0u && sc.doom.kills == 1u);
    CHECK(sc.doom.enemies_left == AR_DOOM_MAX_ENEMIES - 1u);
    CHECK(sc.doom.score >= 150u && sc.doom.sfx_pending == AR_SFX_KILL);

    /* Backup Pistol fires cleanly when ammo == 0 */
    sc.doom.ammo = 0u;
    sc.doom.fire_ticks = 0u;
    arcade_scratch_step(&sc, ARCADE_MODE_DOOM3D, &inp);
    CHECK(sc.doom.ammo == 0u && sc.doom.fire_ticks == 9u && sc.doom.sfx_pending == AR_SFX_SHOT);

    /* Enemy Imp Fireball hits player -> 50% Armor absorption + Pain face + SFX_HURT! */
    sc.doom.hp = 100u;
    sc.doom.armor = 20u;
    sc.doom.projs[0].active = 1u;
    sc.doom.projs[0].kind   = AR_ENEMY_IMP;
    sc.doom.projs[0].ttl    = 30u;
    sc.doom.projs[0].x_q12  = sc.doom.px_q12 + 400;
    sc.doom.projs[0].y_q12  = sc.doom.py_q12;
    sc.doom.projs[0].dx_q12 = -200;
    sc.doom.projs[0].dy_q12 = 0;
    memset(&inp, 0, sizeof(inp));
    arcade_scratch_step(&sc, ARCADE_MODE_DOOM3D, &inp);
    CHECK(sc.doom.projs[0].active == 0u);
    CHECK(sc.doom.armor == 14u && sc.doom.hp == 94u); /* 12 dmg -> 6 armor, 6 HP! */
    CHECK(sc.doom.face_state == AR_FACE_PAIN && sc.doom.pain_ticks > 0u);
    CHECK(sc.doom.sfx_pending == AR_SFX_HURT);

    /* Low HP -> Doomguy bruised face (step away from nearby Medkit first!) */
    sc.doom.px_q12 = 2 * AR_Q12 + 2048;
    sc.doom.py_q12 = 7 * AR_Q12 + 2048;
    sc.doom.pain_ticks = 0u;
    sc.doom.grin_ticks = 0u;
    sc.doom.hp = 30u;
    arcade_scratch_step(&sc, ARCADE_MODE_DOOM3D, &inp);
    CHECK(sc.doom.face_state == AR_FACE_BRUISED);

    /* Collectible Pickups: Medkit (+25 HP), Shotgun Shells (+4 AMMO), Green Armor (+50 ARMOR) -> Evil Grin! */
    sc.doom.px_q12 = sc.doom.pickups[0].x_q12;
    sc.doom.py_q12 = sc.doom.pickups[0].y_q12;
    arcade_scratch_step(&sc, ARCADE_MODE_DOOM3D, &inp);
    CHECK(sc.doom.pickups[0].active == 0u && sc.doom.hp == 55u);
    CHECK(sc.doom.face_state == AR_FACE_GRIN && sc.doom.sfx_pending == AR_SFX_PICKUP);

    sc.doom.px_q12 = sc.doom.pickups[1].x_q12;
    sc.doom.py_q12 = sc.doom.pickups[1].y_q12;
    arcade_scratch_step(&sc, ARCADE_MODE_DOOM3D, &inp);
    CHECK(sc.doom.pickups[1].active == 0u && sc.doom.ammo == 4u && sc.doom.sfx_pending == AR_SFX_PICKUP);

    sc.doom.px_q12 = sc.doom.pickups[2].x_q12;
    sc.doom.py_q12 = sc.doom.pickups[2].y_q12;
    arcade_scratch_step(&sc, ARCADE_MODE_DOOM3D, &inp);
    CHECK(sc.doom.pickups[2].active == 0u && sc.doom.armor == 64u && sc.doom.sfx_pending == AR_SFX_PICKUP);

    /* Exit Switch (14, 12) activation advances wave cleanly! */
    sc.doom.px_q12 = 13 * AR_Q12 + 2048;
    sc.doom.py_q12 = 12 * AR_Q12 + 2048;
    sc.doom.ang10  = 0u;
    inp.pressed = AR_BTN_USE;
    arcade_scratch_step(&sc, ARCADE_MODE_DOOM3D, &inp);
    CHECK(sc.doom.wave == 2u && sc.doom.enemies_left == AR_DOOM_MAX_ENEMIES);

    /* Automap toggle + Mute toggle */
    inp.pressed = AR_BTN_MAP | AR_BTN_MUTE;
    arcade_scratch_step(&sc, ARCADE_MODE_DOOM3D, &inp);
    CHECK(sc.doom.automap_on == 1u && sc.doom.sfx_muted == 1u);

    /* 1i. Render 640x480 RGBA4444 (normal + automap) & 1024x768 EVF ABGR8888 with canary checks */
    u16 *fb640 = alloc_fb16(640u, 480u, 0x0000u);
    CHECK(fb640 != NULL);
    sc.doom.automap_on = 0u;
    CHECK(arcade_scratch_render(&sc, ARCADE_MODE_DOOM3D, fb640, 640u, 480u, 640u, 1u) == 1u);
    CHECK(check_fb16_canary(fb640, 640u, 480u) == 1);
    u32 nonzero = 0u, distinct_colors = 0u;
    u16 last_c = 0u;
    for (u32 i = 0u; i < 640u * 480u; i++) {
        if (fb640[i] != 0x0000u) nonzero++;
        if (fb640[i] != last_c) { distinct_colors++; last_c = fb640[i]; }
    }
    CHECK(nonzero == 640u * 480u);
    CHECK(distinct_colors > 4000u); /* Rich textured walls, skybox, floor, sprites, shotgun & STBAR! */

    /* Render Automap overlay + canary check */
    sc.doom.automap_on = 1u;
    CHECK(arcade_scratch_render(&sc, ARCADE_MODE_DOOM3D, fb640, 640u, 480u, 640u, 1u) == 1u);
    CHECK(check_fb16_canary(fb640, 640u, 480u) == 1);
    free_fb16(fb640);

    u32 *fb1024 = alloc_fb32(1024u, 768u, 0x00000000u);
    CHECK(fb1024 != NULL);
    sc.doom.automap_on = 0u;
    CHECK(arcade_scratch_render(&sc, ARCADE_MODE_DOOM3D, fb1024, 1024u, 768u, 1024u, 2u) == 1u);
    CHECK(check_fb32_canary(fb1024, 1024u, 768u) == 1);
    u32 evf_nz = 0u;
    for (u32 i = 0u; i < 1024u * 768u; i++) if (fb1024[i] != 0u) evf_nz++;
    CHECK(evf_nz == 1024u * 768u);
    free_fb32(fb1024);
    return 0;
}

/* =========================================================================
 * Test 2: Digital Rain (Black) & Rain Over LiveView (Transparent alpha=0)
 * ========================================================================= */
static int test_digital_rain_and_liveview(void) {
    arcade_scratch_t sc;
    memset(&sc, 0, sizeof(sc));
    arcade_scratch_init_mode(&sc, ARCADE_MODE_RAIN_BLACK);

    arcade_input_t inp;
    memset(&inp, 0, sizeof(inp));
    for (u32 t = 0u; t < 30u; t++) {
        arcade_scratch_step(&sc, ARCADE_MODE_RAIN_BLACK, &inp);
    }
    /* Speed adjustment + surge pulse */
    inp.pressed = AR_BTN_UP | AR_BTN_ACTION;
    arcade_scratch_step(&sc, ARCADE_MODE_RAIN_BLACK, &inp);
    CHECK(sc.rain.speed_mul == 3u && sc.rain.surge_ticks == 18u);

    /* Mode 2 ("Digital Rain"): solid black background (0x000F) + bright glyphs */
    u16 *fb_blk = alloc_fb16(640u, 480u, 0x0000u);
    CHECK(fb_blk != NULL);
    CHECK(arcade_scratch_render(&sc, ARCADE_MODE_RAIN_BLACK, fb_blk, 640u, 480u, 640u, 1u) == 1u);
    CHECK(check_fb16_canary(fb_blk, 640u, 480u) == 1);
    u32 blk_bg = 0u, blk_glyph = 0u;
    for (u32 i = 0u; i < 640u * 480u; i++) {
        CHECK((fb_blk[i] & 0xFu) == 0xFu); /* Every pixel opaque on black backdrop */
        if (fb_blk[i] == 0x000Fu) blk_bg++;
        else blk_glyph++;
    }
    CHECK(blk_bg > 100000u && blk_glyph > 2000u);
    free_fb16(fb_blk);

    /* Mode 3 ("Rain Over LiveView"): transparent 0x0000 background + bright glyphs + HUD preserved! */
    u16 *fb_lv = alloc_fb16(640u, 480u, 0x0000u);
    CHECK(fb_lv != NULL);
    /* Place opaque Sony HUD sentinel bar along bottom y=460..479 */
    for (u32 y = 460u; y < 480u; y++) {
        for (u32 x = 0u; x < 640u; x++) fb_lv[y * 640u + x] = 0x123Fu;
    }
    CHECK(arcade_scratch_render(&sc, ARCADE_MODE_RAIN_LIVE, fb_lv, 640u, 480u, 640u, 1u) == 1u);
    CHECK(check_fb16_canary(fb_lv, 640u, 480u) == 1);
    u32 lv_trans = 0u, lv_glyph = 0u;
    for (u32 y = 0u; y < 460u; y++) {
        for (u32 x = 0u; x < 640u; x++) {
            u16 px = fb_lv[y * 640u + x];
            if (px == 0x0000u) lv_trans++;
            else {
                CHECK((px & 0xFu) > 0u);          /* Non-zero alpha */
                CHECK(((px >> 8u) & 0xFu) >= 2u); /* Phosphor green channel active */
                lv_glyph++;
            }
        }
    }
    CHECK(lv_trans > 100000u && lv_glyph > 2000u);
    /* Verify Sony HUD sentinel untouched */
    for (u32 y = 460u; y < 480u; y++) {
        for (u32 x = 0u; x < 640u; x++) CHECK(fb_lv[y * 640u + x] == 0x123Fu);
    }
    free_fb16(fb_lv);

    /* Also verify 1024x768 EVF transparent overlay canary safety */
    u16 *fb_evf = alloc_fb16(1024u, 768u, 0x0000u);
    CHECK(fb_evf != NULL);
    CHECK(arcade_scratch_render(&sc, ARCADE_MODE_RAIN_LIVE, fb_evf, 1024u, 768u, 1024u, 1u) == 1u);
    CHECK(check_fb16_canary(fb_evf, 1024u, 768u) == 1);
    free_fb16(fb_evf);
    return 0;
}

/* =========================================================================
 * Test 3: Cinema Snake — Steering, Anti-Reversal, Eating, Collision & Restart
 * ========================================================================= */
static int test_cinema_snake(void) {
    arcade_scratch_t sc;
    memset(&sc, 0, sizeof(sc));
    arcade_scratch_init_mode(&sc, ARCADE_MODE_SNAKE);
    CHECK(sc.snake.len == 5u && sc.snake.score == 0u && sc.snake.game_over == 0u);

    /* Anti-180-reversal guard: moving RIGHT, pressing LEFT must NOT reverse into neck */
    arcade_input_t inp;
    memset(&inp, 0, sizeof(inp));
    inp.pressed = AR_BTN_LEFT;
    inp.held    = AR_BTN_LEFT;
    for (u32 t = 0u; t < 6u; t++) arcade_scratch_step(&sc, ARCADE_MODE_SNAKE, &inp);
    CHECK(sc.snake.dir == AR_SNAKE_DIR_RIGHT && sc.snake.game_over == 0u);

    /* Place food directly ahead of head -> eat -> score +10, len +1, high_score updated */
    sc.snake.food_x = (u8)(sc.snake.body_x[0] + 1u);
    sc.snake.food_y = sc.snake.body_y[0];
    memset(&inp, 0, sizeof(inp));
    for (u32 t = 0u; t < 6u; t++) arcade_scratch_step(&sc, ARCADE_MODE_SNAKE, &inp);
    CHECK(sc.snake.len == 6u && sc.snake.score == 10u && sc.snake.high_score == 10u);

    /* Wheel turn right (+1) changes heading RIGHT -> DOWN */
    inp.wheel_step = 1;
    arcade_scratch_step(&sc, ARCADE_MODE_SNAKE, &inp);
    inp.wheel_step = 0;
    for (u32 t = 0u; t < 6u; t++) arcade_scratch_step(&sc, ARCADE_MODE_SNAKE, &inp);
    CHECK(sc.snake.dir == AR_SNAKE_DIR_DOWN);

    /* Drive straight down into bottom wall -> game_over == 1 */
    for (u32 t = 0u; t < 120u && !sc.snake.game_over; t++) {
        arcade_scratch_step(&sc, ARCADE_MODE_SNAKE, &inp);
    }
    CHECK(sc.snake.game_over == 1u);

    /* Render game-over frame & verify bounds on 640x480 and 1024x768 */
    u16 *fb = alloc_fb16(640u, 480u, 0x0000u);
    CHECK(arcade_scratch_render(&sc, ARCADE_MODE_SNAKE, fb, 640u, 480u, 640u, 1u) == 1u);
    CHECK(check_fb16_canary(fb, 640u, 480u) == 1);
    free_fb16(fb);

    /* Wait out over_lock then press Center -> instant restart preserving high_score == 10 */
    for (u32 t = 0u; t < 12u; t++) arcade_scratch_step(&sc, ARCADE_MODE_SNAKE, &inp);
    inp.pressed = AR_BTN_ACTION;
    arcade_scratch_step(&sc, ARCADE_MODE_SNAKE, &inp);
    CHECK(sc.snake.game_over == 0u && sc.snake.score == 0u && sc.snake.high_score == 10u && sc.snake.len == 5u);
    return 0;
}

/* =========================================================================
 * Test 4: Lens Breakout — Paddle Wheel/D-pad, Bricks, Scoring, Lives & Restart
 * ========================================================================= */
static int test_lens_breakout(void) {
    arcade_scratch_t sc;
    memset(&sc, 0, sizeof(sc));
    arcade_scratch_init_mode(&sc, ARCADE_MODE_BREAKOUT);
    CHECK(sc.brk.lives == 3u && sc.brk.bricks_left == AR_BRK_TOTAL && sc.brk.stage == 1u);

    /* Wheel moves paddle right & clamps cleanly inside field */
    arcade_input_t inp;
    memset(&inp, 0, sizeof(inp));
    i32 start_pad = sc.brk.pad_x;
    inp.wheel_step = 2;
    arcade_scratch_step(&sc, ARCADE_MODE_BREAKOUT, &inp);
    CHECK(sc.brk.pad_x > start_pad);
    for (u32 t = 0u; t < 40u; t++) arcade_scratch_step(&sc, ARCADE_MODE_BREAKOUT, &inp);
    CHECK(sc.brk.pad_x == AR_BRK_FIELD_W - AR_BRK_PAD_W - 4);

    /* Serve ball immediately & aim straight up into bottom brick row */
    sc.brk.serve_wait = 0u;
    sc.brk.ball_x_q8  = (10 + 27) << 8; /* center of col 0 brick */
    sc.brk.ball_y_q8  = (28 + 5 * 20 + 18) << 8;
    sc.brk.ball_dx_q8 = 0;
    sc.brk.ball_dy_q8 = -1024;
    memset(&inp, 0, sizeof(inp));
    for (u32 t = 0u; t < 6u; t++) arcade_scratch_step(&sc, ARCADE_MODE_BREAKOUT, &inp);
    CHECK(sc.brk.bricks_left == AR_BRK_TOTAL - 1u);
    CHECK(sc.brk.score == 10u);
    CHECK(sc.brk.ball_dy_q8 > 0); /* Bounced downward */

    /* Paddle bounce reflection */
    sc.brk.pad_x      = 250;
    sc.brk.ball_x_q8  = 292 << 8;
    sc.brk.ball_y_q8  = (AR_BRK_PAD_Y - AR_BRK_BALL_R - 1) << 8;
    sc.brk.ball_dx_q8 = 256;
    sc.brk.ball_dy_q8 = 1024;
    arcade_scratch_step(&sc, ARCADE_MODE_BREAKOUT, &inp);
    CHECK(sc.brk.ball_dy_q8 < 0); /* Reflected back up */

    /* Clear last brick -> stage advances to 2 and all 60 bricks respawn */
    for (u32 i = 0u; i < AR_BRK_TOTAL; i++) sc.brk.bricks[i] = 0u;
    sc.brk.bricks[0]   = 1u; /* Top row f/1.2 = 60 pts + 200 stage bonus */
    sc.brk.bricks_left = 1u;
    sc.brk.ball_x_q8   = (10 + 27) << 8;
    sc.brk.ball_y_q8   = (28 + 18) << 8;
    sc.brk.ball_dx_q8  = 0;
    sc.brk.ball_dy_q8  = -1024;
    for (u32 t = 0u; t < 4u; t++) arcade_scratch_step(&sc, ARCADE_MODE_BREAKOUT, &inp);
    CHECK(sc.brk.stage == 2u && sc.brk.bricks_left == AR_BRK_TOTAL && sc.brk.score >= 270u);

    /* Lose all 3 lives -> game_over == 1 -> restart preserves high_score */
    for (u32 l = 0u; l < 3u; l++) {
        sc.brk.serve_wait = 0u;
        sc.brk.ball_y_q8  = (AR_BRK_FIELD_H + AR_BRK_BALL_R) << 8;
        sc.brk.ball_dy_q8 = 1024;
        arcade_scratch_step(&sc, ARCADE_MODE_BREAKOUT, &inp);
    }
    CHECK(sc.brk.game_over == 1u && sc.brk.lives == 0u);

    u16 *fb = alloc_fb16(1024u, 768u, 0x0000u);
    CHECK(arcade_scratch_render(&sc, ARCADE_MODE_BREAKOUT, fb, 1024u, 768u, 1024u, 1u) == 1u);
    CHECK(check_fb16_canary(fb, 1024u, 768u) == 1);
    free_fb16(fb);

    for (u32 t = 0u; t < 14u; t++) arcade_scratch_step(&sc, ARCADE_MODE_BREAKOUT, &inp);
    inp.pressed = AR_BTN_ACTION;
    arcade_scratch_step(&sc, ARCADE_MODE_BREAKOUT, &inp);
    CHECK(sc.brk.game_over == 0u && sc.brk.lives == 3u && sc.brk.high_score >= 270u);
    return 0;
}

/* =========================================================================
 * Test 5: Read-Only InfraInput Lookup & Full Auto-Exit + 2-Frame Clean Wipe
 * ========================================================================= */
static int test_infrainput_ro_and_auto_exit(void) {
    /* 5a. Synthetic Ver. 2.01 InfraInput cfg_tbl (stride 0x30) + cache_tbl (stride 0x2C) */
    static const u32 k_sorted_keys[5] = {
        PHY_KEY_TACT_UP, PHY_KEY_TACT_LEFT, PHY_KEY_TACT_MENU,
        PHY_KEY_TACT_ENTER, PHY_DIAL_REAR_SIGNED
    };
    u8 cfg_buf[5u * 0x30u];
    u8 cache_buf[5u * 0x2Cu];
    memset(cfg_buf, 0, sizeof(cfg_buf));
    memset(cache_buf, 0, sizeof(cache_buf));
    for (u32 i = 0u; i < 5u; i++) {
        *(u32 *)(cfg_buf + i * 0x30u + 0x08u) = k_sorted_keys[i];
        *(u32 *)(cache_buf + i * 0x2Cu + 0x00u) = k_sorted_keys[i];
    }
    *(u32 *)(cache_buf + 0u * 0x2Cu + 0x08u) = 1u;          /* UP pressed */
    *(u32 *)(cache_buf + 1u * 0x2Cu + 0x08u) = 0x7FFFFFFEu; /* LEFT uninit/invalid */
    *(u32 *)(cache_buf + 2u * 0x2Cu + 0x08u) = 0u;          /* MENU released */
    *(u32 *)(cache_buf + 3u * 0x2Cu + 0x08u) = 1u;          /* ENTER pressed */
    *(u32 *)(cache_buf + 3u * 0x2Cu + 0x20u) = 7u;          /* repeat count = 7 */
    *(i32 *)(cache_buf + 4u * 0x2Cu + 0x08u) = -1;          /* REAR_DIAL CCW */
    *(u32 *)(cache_buf + 4u * 0x2Cu + 0x20u) = 42u;

    u32 st = 0u, rep = 0u;
    CHECK(ar_infra_lookup_ro((u64)(uintptr_t)cfg_buf, 5u, (u64)(uintptr_t)cache_buf, PHY_KEY_TACT_UP, &st, &rep) == 1);
    CHECK(st == 1u && ar_infra_status_valid(st) == 1);
    CHECK(ar_infra_lookup_ro((u64)(uintptr_t)cfg_buf, 5u, (u64)(uintptr_t)cache_buf, PHY_KEY_TACT_LEFT, &st, &rep) == 1);
    CHECK(ar_infra_status_valid(st) == 0); /* Rejects 0x7FFFFFFE */
    CHECK(ar_infra_lookup_ro((u64)(uintptr_t)cfg_buf, 5u, (u64)(uintptr_t)cache_buf, PHY_KEY_TACT_ENTER, &st, &rep) == 1);
    CHECK(st == 1u && rep == 7u);
    CHECK(ar_infra_lookup_ro((u64)(uintptr_t)cfg_buf, 5u, (u64)(uintptr_t)cache_buf, PHY_DIAL_REAR_SIGNED, &st, &rep) == 1);
    CHECK((i32)st == -1 && ar_infra_status_valid(st) == 1 && rep == 42u);
    CHECK(ar_infra_lookup_ro((u64)(uintptr_t)cfg_buf, 5u, (u64)(uintptr_t)cache_buf, 0xDEADBEEFu, &st, &rep) == 0);

    /* 5a-2. ScreenManager z-order resolution (LiveView vs Menu vs Group-1 Dialog) */
    {
        u64 view9[9] = { 0 };
        u64 ctrl3[3] = { 0x10000ULL, 0ULL, 0ULL };
        u32 sid3[3]  = { 0u, 0x31au, 0x4b7u };
        CHECK(ar_resolve_scrmgr_top_sid(view9, ctrl3, sid3) == 0u);     /* LiveView LCD */
        view9[1] = 0x20000ULL;
        CHECK(ar_resolve_scrmgr_top_sid(view9, ctrl3, sid3) == 0x2e1u); /* Sub-overlay Menu */
        ctrl3[1] = 0x30000ULL;
        CHECK(ar_resolve_scrmgr_top_sid(view9, ctrl3, sid3) == 0x31au); /* Group-1 Modal Dialog */
    }

    /* 5a-3. Dial Latch Anti-Infinite-Spin Proof (libObj.so:0x000d0c84 does NOT clear dial status!) */
    {
        static const u32 k_dial_test_keys[4] = {
            PHY_KEY_TACT_UP, PHY_DIAL_WHEEL_LEFT, PHY_DIAL_WHEEL_RIGHT, PHY_DIAL_REAR_SIGNED
        };
        u8 dcfg[4u * 0x30u];
        u8 dcache[4u * 0x2Cu];
        memset(dcfg, 0, sizeof(dcfg));
        memset(dcache, 0, sizeof(dcache));
        for (u32 i = 0u; i < 4u; i++) {
            *(u32 *)(dcfg   + i * 0x30u + 0x08u) = k_dial_test_keys[i];
            *(u32 *)(dcache + i * 0x2Cu + 0x00u) = k_dial_test_keys[i];
        }
        /* Pre-existing latched non-zero dial statuses BEFORE entering Arcade! */
        *(u32 *)(dcache + 1u * 0x2Cu + 0x08u) = 0u;   /* WHEEL_LEFT idle */
        *(u32 *)(dcache + 1u * 0x2Cu + 0x20u) = 3u;
        *(u32 *)(dcache + 2u * 0x2Cu + 0x08u) = 1u;   /* WHEEL_RIGHT latched st=1 */
        *(u32 *)(dcache + 2u * 0x2Cu + 0x20u) = 10u;
        *(i32 *)(dcache + 3u * 0x2Cu + 0x08u) = -1;   /* REAR_SIGNED latched sst=-1 */
        *(u32 *)(dcache + 3u * 0x2Cu + 0x20u) = 42u;

        reset_host_env();
        arcade_input_t dinp;
        /* Tick 0 (first_init baseline): MUST emit wheel_step == 0 despite non-zero latched status! */
        ar_poll_infra_tables(&g_arcade_host_data, (u64)(uintptr_t)dcfg, 4u, (u64)(uintptr_t)dcache, &dinp);
        CHECK(dinp.wheel_step == 0);
        CHECK(g_arcade_host_data.wheel_init == 1u);

        /* Ticks 1..20: steady non-zero cached dial status MUST emit wheel_step == 0 on ALL 20 ticks! */
        for (u32 t = 0u; t < 20u; t++) {
            g_arcade_host_data.ticks = t;
            ar_poll_infra_tables(&g_arcade_host_data, (u64)(uintptr_t)dcfg, 4u, (u64)(uintptr_t)dcache, &dinp);
            CHECK(dinp.wheel_step == 0);
        }

        /* Single discrete CW click (rep 10 -> 11, st=1): emits +1 ONCE, then 0 for 5 steady ticks */
        *(u32 *)(dcache + 2u * 0x2Cu + 0x20u) = 11u;
        ar_poll_infra_tables(&g_arcade_host_data, (u64)(uintptr_t)dcfg, 4u, (u64)(uintptr_t)dcache, &dinp);
        CHECK(dinp.wheel_step == 1);
        for (u32 t = 0u; t < 5u; t++) {
            ar_poll_infra_tables(&g_arcade_host_data, (u64)(uintptr_t)dcfg, 4u, (u64)(uintptr_t)dcache, &dinp);
            CHECK(dinp.wheel_step == 0);
        }

        /* Discrete release (st 1 -> 0, rep unchanged): MUST NOT false-fire */
        *(u32 *)(dcache + 2u * 0x2Cu + 0x08u) = 0u;
        ar_poll_infra_tables(&g_arcade_host_data, (u64)(uintptr_t)dcfg, 4u, (u64)(uintptr_t)dcache, &dinp);
        CHECK(dinp.wheel_step == 0);

        /* Signed dial CCW click (rep 42 -> 43, sst=-1): emits -1 ONCE, then 0 for 5 steady ticks */
        *(u32 *)(dcache + 3u * 0x2Cu + 0x20u) = 43u;
        ar_poll_infra_tables(&g_arcade_host_data, (u64)(uintptr_t)dcfg, 4u, (u64)(uintptr_t)dcache, &dinp);
        CHECK(dinp.wheel_step == -1);
        for (u32 t = 0u; t < 5u; t++) {
            ar_poll_infra_tables(&g_arcade_host_data, (u64)(uintptr_t)dcfg, 4u, (u64)(uintptr_t)dcache, &dinp);
            CHECK(dinp.wheel_step == 0);
        }

        /* Signed dial direction reversal (sst -1 -> +1): emits +1 ONCE, then 0 for 5 steady ticks */
        *(i32 *)(dcache + 3u * 0x2Cu + 0x08u) = 1;
        ar_poll_infra_tables(&g_arcade_host_data, (u64)(uintptr_t)dcfg, 4u, (u64)(uintptr_t)dcache, &dinp);
        CHECK(dinp.wheel_step == 1);
        for (u32 t = 0u; t < 5u; t++) {
            ar_poll_infra_tables(&g_arcade_host_data, (u64)(uintptr_t)dcfg, 4u, (u64)(uintptr_t)dcache, &dinp);
            CHECK(dinp.wheel_step == 0);
        }

        /* Invalid status sentinel (0x7FFFFFFE) with changing rep MUST emit 0 */
        *(u32 *)(dcache + 3u * 0x2Cu + 0x08u) = 0x7FFFFFFEu;
        *(u32 *)(dcache + 3u * 0x2Cu + 0x20u) = 44u;
        ar_poll_infra_tables(&g_arcade_host_data, (u64)(uintptr_t)dcfg, 4u, (u64)(uintptr_t)dcache, &dinp);
        CHECK(dinp.wheel_step == 0);
    }

    /* 5b. Full block lifecycle: Menu Armed -> LiveView Active -> Auto-Exit on Menu / REC / Playback / Off / L38 */
    reset_host_env();
    CHECK(arcade_avail() == 0u);
    CHECK(arcade_cond() == 1u);
    CHECK(arcade_get() == 0u);

    /* Select Row 1 ("Mini-DOOM 3D") while Menu (sid=0x2E1) is still open */
    g_mock_sid = 0x2E1u;
    arcade_set(ARCADE_MODE_DOOM3D);
    CHECK(arcade_get() == ARCADE_MODE_DOOM3D);
    CHECK(arcade_commit(ARCADE_ALIASES[ARCADE_MODE_DOOM3D]) == 1u);
    CHECK(g_arcade_host_data.mode == ARCADE_MODE_DOOM3D);
    CHECK(g_arcade_host_data.phase == ARCADE_PHASE_ARMED);
    CHECK(g_mock_spawns == 1u);

    arcade_scratch_t *sc = alloc_scratch_anon(&g_arcade_host_data);
    CHECK(sc != NULL && g_arcade_host_data.mmap_live == 1u);
    g_arcade_host_data.scratch_ptr = (u64)(uintptr_t)sc;

    /* While Menu is still open (ARMED), hook returns 0 (does NOT draw over Sony Menu!) */
    CHECK(arcade_worker_step(sc) == 1);
    CHECK(g_arcade_host_data.phase == ARCADE_PHASE_ARMED);
    CHECK(arcade_render_offbitmap(NULL, 0u, 0u, 0u, 0u, 2u) == 0u);

    /* Return to LiveView (sid=0) -> transitions immediately to ACTIVE & renders! */
    g_mock_sid = 0u;
    CHECK(arcade_worker_step(sc) == 1);
    CHECK(g_arcade_host_data.phase == ARCADE_PHASE_ACTIVE);
    CHECK(arcade_render_offbitmap(NULL, 0u, 0u, 0u, 0u, 2u) == 1u);

    u16 *fb = alloc_fb16(640u, 480u, 0x0000u);
    CHECK(arcade_render_offbitmap(fb, 640u, 480u, 640u, 1u, 2u) == 1u);
    CHECK(g_arcade_host_data.frames_rendered == 1u);
    CHECK(fb[240u * 640u + 320u] != 0x0000u);

    /* 5b-2. Spinlock Mutual-Exclusion Proof: contended lock NEVER mutates sc or drops lock ownership! */
    {
        g_arcade_host_data.state_lock = 1u;
        CHECK(ar_lock_tryacquire(&g_arcade_host_data, 64u) == 0);
        CHECK(g_arcade_host_data.state_lock == 1u);

        /* Worker ACTIVE step under contended lock skips cleanly without touching sc or releasing lock */
        u32 ticks_before   = g_arcade_host_data.ticks;
        u32 sc_ticks_before = sc->total_ticks;
        CHECK(arcade_worker_step(sc) == 1);
        CHECK(g_arcade_host_data.state_lock == 1u);
        CHECK(g_arcade_host_data.ticks == ticks_before);
        CHECK(sc->total_ticks == sc_ticks_before);

        /* Worker ARMED->ACTIVE transition under contended lock stays ARMED without releasing lock */
        g_arcade_host_data.phase = ARCADE_PHASE_ARMED;
        CHECK(arcade_worker_step(sc) == 1);
        CHECK(g_arcade_host_data.phase == ARCADE_PHASE_ARMED);
        CHECK(g_arcade_host_data.state_lock == 1u);
        g_arcade_host_data.phase = ARCADE_PHASE_ACTIVE;

        /* GFX render under contended lock skips frame cleanly without releasing lock or leaking inflight */
        u32 fr_before = g_arcade_host_data.frames_rendered;
        CHECK(arcade_render_offbitmap(fb, 640u, 480u, 640u, 1u, 2u) == 0u);
        CHECK(g_arcade_host_data.state_lock == 1u);
        CHECK(g_arcade_host_data.frames_rendered == fr_before);
        CHECK(g_arcade_host_data.render_inflight == 0u);

        /* Releasing lock immediately restores both worker step and GFX render cleanly */
        ar_lock_release(&g_arcade_host_data);
        CHECK(g_arcade_host_data.state_lock == 0u);
        CHECK(arcade_worker_step(sc) == 1);
        CHECK(g_arcade_host_data.ticks == ticks_before + 1u);
        CHECK(g_arcade_host_data.state_lock == 0u);
        CHECK(arcade_render_offbitmap(fb, 640u, 480u, 640u, 1u, 2u) == 1u);
        CHECK(g_arcade_host_data.frames_rendered == fr_before + 1u);
        CHECK(g_arcade_host_data.state_lock == 0u);
    }

    /* Auto-Exit #1: Physical MENU button press -> instant exit! */
    g_mock_inp.held = AR_BTN_MENU;
    CHECK(arcade_worker_step(sc) == 0);
    CHECK(g_arcade_host_data.exit_reason == ARCADE_EXIT_MENU_KEY);
    g_mock_inp.held = 0u;

    /* Auto-Exit #2: REC started -> instant exit on BOTH worker & GFX render hook! */
    g_mock_rec = 1u;
    CHECK(arcade_worker_step(sc) == 0);
    CHECK(g_arcade_host_data.exit_reason == ARCADE_EXIT_REC_START);
    CHECK(arcade_render_offbitmap(fb, 640u, 480u, 640u, 1u, 2u) == 0u);
    g_mock_rec = 0u;

    /* Auto-Exit #3: Playback mode (sm=4) -> instant exit! */
    g_arcade_host_data.mode      = ARCADE_MODE_SNAKE;
    g_arcade_host_data.phase     = ARCADE_PHASE_ACTIVE;
    g_arcade_host_data.ready_seq = 5u;
    g_mock_sm = 4u;
    CHECK(arcade_worker_step(sc) == 0);
    CHECK(g_arcade_host_data.exit_reason == ARCADE_EXIT_PLAYBACK);
    CHECK(arcade_render_offbitmap(fb, 640u, 480u, 640u, 1u, 4u) == 0u);
    g_mock_sm = 2u;

    /* Auto-Exit #4: Row 0 "Off" -> instant exit, 0 CPU, 0 drawing */
    g_arcade_host_data.mode      = ARCADE_MODE_BREAKOUT;
    g_arcade_host_data.phase     = ARCADE_PHASE_ACTIVE;
    g_arcade_host_data.ready_seq = 9u;
    CHECK(arcade_commit(ARCADE_ALIASES[ARCADE_MODE_OFF]) == 1u);
    CHECK(g_arcade_host_data.mode == ARCADE_MODE_OFF);
    CHECK(arcade_worker_step(sc) == 0);
    CHECK(g_arcade_host_data.exit_reason == ARCADE_EXIT_USER_OFF);
    CHECK(arcade_render_offbitmap(fb, 640u, 480u, 640u, 1u, 2u) == 0u);

    /* Explicit 2-frame clean framebuffer wipe test */
    sc->wipe_frames_left = 2u;
    for (u32 i = 0u; i < 640u * 480u; i++) fb[i] = 0xABCDu;
    CHECK(arcade_scratch_render(sc, ARCADE_MODE_OFF, fb, 640u, 480u, 640u, 1u) == 1u);
    CHECK(sc->wipe_frames_left == 1u);
    for (u32 i = 0u; i < 640u * 480u; i++) CHECK(fb[i] == 0x0000u);
    /* Second frame (double-buffer back buffer) */
    for (u32 i = 0u; i < 640u * 480u; i++) fb[i] = 0x1234u;
    CHECK(arcade_scratch_render(sc, ARCADE_MODE_OFF, fb, 640u, 480u, 640u, 1u) == 1u);
    CHECK(sc->wipe_frames_left == 0u);
    for (u32 i = 0u; i < 640u * 480u; i++) CHECK(fb[i] == 0x0000u);
    /* Third call returns 0 (zero overhead once 2-frame wipe finishes) */
    CHECK(arcade_scratch_render(sc, ARCADE_MODE_OFF, fb, 640u, 480u, 640u, 1u) == 0u);
    free_fb16(fb);

    /* Auto-Exit #5: Level 38 synchronous teardown frees lazy scratch (mmap_live == 0) & triggers 2x redraw! */
    u32 before_redraws = g_mock_redraws;
    g_arcade_host_data.mode         = ARCADE_MODE_DOOM3D;
    g_arcade_host_data.phase        = ARCADE_PHASE_ACTIVE;
    g_arcade_host_data.worker_state = ARCADE_WORKER_STOPPED;
    arcade_teardown_sync();
    CHECK(g_arcade_host_data.shutdown == 1u);
    CHECK(g_arcade_host_data.mode == ARCADE_MODE_OFF);
    CHECK(g_arcade_host_data.phase == ARCADE_PHASE_OFF);
    CHECK(g_arcade_host_data.ready_seq == 0u);
    CHECK(g_arcade_host_data.mmap_live == 0u);
    CHECK(g_arcade_host_data.scratch_ptr == 0ULL);
    CHECK(g_arcade_host_data.teardown_ok == 1u);
    CHECK(g_arcade_host_data.exit_reason == ARCADE_EXIT_L38_SHUTDOWN);
    CHECK(g_mock_redraws >= before_redraws + 2u);
    CHECK(g_mock_allocs == g_mock_frees);

    /* Auto-Exit #6: Full arcade_worker_main() lifecycle (alloc -> MENU exit -> 2-frame wipe -> munmap!) */
    reset_host_env();
    g_mock_sid = 0u;
    g_mock_inp.held = AR_BTN_MENU;
    g_arcade_host_data.mode  = ARCADE_MODE_DOOM3D;
    g_arcade_host_data.phase = ARCADE_PHASE_ACTIVE;
    arcade_worker_main(NULL);
    CHECK(g_arcade_host_data.worker_state == ARCADE_WORKER_STOPPED);
    CHECK(g_arcade_host_data.worker_exits == 1u);
    CHECK(g_arcade_host_data.mmap_live == 0u);
    CHECK(g_arcade_host_data.scratch_ptr == 0ULL);
    CHECK(g_arcade_host_data.mode == ARCADE_MODE_OFF);
    CHECK(g_arcade_host_data.exit_reason == ARCADE_EXIT_MENU_KEY);
    CHECK(g_mock_redraws >= 2u);
    CHECK(g_mock_allocs == g_mock_frees);
    return 0;
}


/* =========================================================================
 * Test 6: Upstream Key-Guard Classifier, Swallow/Latch & Safety Passthrough
 * ========================================================================= */
static void make_key_ev(u32 ev[8], u32 key_id, i32 status, u32 repeat) {
    memset(ev, 0, 8u * sizeof(u32));
    ev[0] = key_id;          /* +0x00: Ver. 2.01 UIBIZ_KEY_* logical ID */
    ev[2] = (u32)status;     /* +0x08: 1=press, 0=release, signed=dial */
    ev[5] = repeat;          /* +0x14: repeat flag */
}

static int test_key_guard_swallow_and_passthrough(void) {
    /* 6a. Exhaustive classifier checks */
    {
        u32 btn = 0u, ex = 0u;
        i32 wd  = 0;
        /* D-pad / Joystick */
        CHECK(arcade_classify_key_event(LOG_KEY_TACT_UP,    1, &btn, &wd, &ex) == ARCADE_KEY_SWALLOW && btn == AR_BTN_UP);
        CHECK(arcade_classify_key_event(LOG_KEY_TACT_DOWN,  1, &btn, &wd, &ex) == ARCADE_KEY_SWALLOW && btn == AR_BTN_DOWN);
        CHECK(arcade_classify_key_event(LOG_KEY_TACT_LEFT,  1, &btn, &wd, &ex) == ARCADE_KEY_SWALLOW && btn == AR_BTN_LEFT);
        CHECK(arcade_classify_key_event(LOG_KEY_TACT_RIGHT, 1, &btn, &wd, &ex) == ARCADE_KEY_SWALLOW && btn == AR_BTN_RIGHT);
        /* Action & Use keys: Center, C1 (Fire/Use), C2, Trash/Delete */
        CHECK(arcade_classify_key_event(LOG_KEY_TACT_ENTER,   1, &btn, &wd, &ex) == ARCADE_KEY_SWALLOW && btn == AR_BTN_ACTION);
        CHECK(arcade_classify_key_event(LOG_KEY_TACT_CUSTOM,  1, &btn, &wd, &ex) == ARCADE_KEY_SWALLOW && btn == (AR_BTN_ACTION | AR_BTN_USE));
        CHECK(arcade_classify_key_event(LOG_KEY_TACT_CUSTOM2, 1, &btn, &wd, &ex) == ARCADE_KEY_SWALLOW && btn == AR_BTN_ACTION);
        CHECK(arcade_classify_key_event(LOG_KEY_TACT_DELETE,  1, &btn, &wd, &ex) == ARCADE_KEY_SWALLOW && btn == AR_BTN_ACTION);
        /* Camera LiveView keys swallowed & mapped cleanly: DISP=Map, Fn/ISO=Mute, Drive/WB=Strafe, AEL/AF-ON=Use */
        CHECK(arcade_classify_key_event(LOG_KEY_TACT_DISP,    1, &btn, &wd, &ex) == ARCADE_KEY_SWALLOW && btn == AR_BTN_MAP);
        CHECK(arcade_classify_key_event(LOG_KEY_TACT_ISO,     1, &btn, &wd, &ex) == ARCADE_KEY_SWALLOW && btn == AR_BTN_MUTE);
        CHECK(arcade_classify_key_event(LOG_KEY_TACT_DRIVE,   1, &btn, &wd, &ex) == ARCADE_KEY_SWALLOW && btn == AR_BTN_STRAFE_L);
        CHECK(arcade_classify_key_event(LOG_KEY_TACT_WB,      1, &btn, &wd, &ex) == ARCADE_KEY_SWALLOW && btn == AR_BTN_STRAFE_R);
        CHECK(arcade_classify_key_event(LOG_KEY_TACT_FN,      1, &btn, &wd, &ex) == ARCADE_KEY_SWALLOW && btn == AR_BTN_MUTE);
        CHECK(arcade_classify_key_event(LOG_KEY_TACT_AEL,     1, &btn, &wd, &ex) == ARCADE_KEY_SWALLOW && btn == AR_BTN_USE);
        CHECK(arcade_classify_key_event(LOG_KEY_RELEASE_AFON, 1, &btn, &wd, &ex) == ARCADE_KEY_SWALLOW && btn == AR_BTN_USE);
        /* ALL Dials & Control Wheel (0x02D8..0x02F8) */
        CHECK(arcade_classify_key_event(LOG_DIAL_KURU_LEFT,    1, &btn, &wd, &ex) == ARCADE_KEY_SWALLOW && wd == -1);
        CHECK(arcade_classify_key_event(LOG_DIAL_KURU_RIGHT,   1, &btn, &wd, &ex) == ARCADE_KEY_SWALLOW && wd ==  1);
        CHECK(arcade_classify_key_event(LOG_DIAL_WHEEL_LEFT,   1, &btn, &wd, &ex) == ARCADE_KEY_SWALLOW && wd == -1);
        CHECK(arcade_classify_key_event(LOG_DIAL_WHEEL_RIGHT,  1, &btn, &wd, &ex) == ARCADE_KEY_SWALLOW && wd ==  1);
        CHECK(arcade_classify_key_event(LOG_DIAL_REAR_SIGNED,  1024, &btn, &wd, &ex) == ARCADE_KEY_SWALLOW && wd ==  1);
        CHECK(arcade_classify_key_event(LOG_DIAL_REAR_SIGNED, -1024, &btn, &wd, &ex) == ARCADE_KEY_SWALLOW && wd == -1);
        CHECK(arcade_classify_key_event(LOG_DIAL_FRONT_SIGNED,   30, &btn, &wd, &ex) == ARCADE_KEY_SWALLOW && wd ==  1);
        CHECK(arcade_classify_key_event(LOG_DIAL_FRONT_SIGNED,  -30, &btn, &wd, &ex) == ARCADE_KEY_SWALLOW && wd == -1);
        CHECK(arcade_classify_key_event(LOG_DIAL_CTRL_SIGNED,    24, &btn, &wd, &ex) == ARCADE_KEY_SWALLOW && wd ==  1);
        CHECK(arcade_classify_key_event(LOG_DIAL_CTRL_SIGNED,   -24, &btn, &wd, &ex) == ARCADE_KEY_SWALLOW && wd == -1);
        /* ALWAYS PASS THROUGH + Auto-Exit: MENU, REC, PLAY */
        CHECK(arcade_classify_key_event(LOG_KEY_TACT_MENU,      1, &btn, &wd, &ex) == ARCADE_KEY_EXIT_PASS && ex == ARCADE_EXIT_MENU_KEY);
        CHECK(arcade_classify_key_event(LOG_KEY_TACT_STARTSTOP, 1, &btn, &wd, &ex) == ARCADE_KEY_EXIT_PASS && ex == ARCADE_EXIT_REC_START);
        CHECK(arcade_classify_key_event(LOG_KEY_TACT_PLAY,      1, &btn, &wd, &ex) == ARCADE_KEY_EXIT_PASS && ex == ARCADE_EXIT_PLAYBACK);
        /* ALWAYS PASS THROUGH untouched: S1, S2, Power, Mode Dial */
        CHECK(arcade_classify_key_event(LOG_KEY_TACT_LOCK,     1, &btn, &wd, &ex) == ARCADE_KEY_PASSTHROUGH);
        CHECK(arcade_classify_key_event(LOG_KEY_RELEASE_LOCK,  0, &btn, &wd, &ex) == ARCADE_KEY_PASSTHROUGH);
        CHECK(arcade_classify_key_event(LOG_KEY_TACT_CAP,      1, &btn, &wd, &ex) == ARCADE_KEY_PASSTHROUGH);
        CHECK(arcade_classify_key_event(LOG_KEY_RELEASE_CAP,   0, &btn, &wd, &ex) == ARCADE_KEY_PASSTHROUGH);
        CHECK(arcade_classify_key_event(LOG_KEY_SLIKEY_POWER,  1, &btn, &wd, &ex) == ARCADE_KEY_PASSTHROUGH);
        CHECK(arcade_classify_key_event(LOG_KEY_TACT_POWER,    1, &btn, &wd, &ex) == ARCADE_KEY_PASSTHROUGH);
        CHECK(arcade_classify_key_event(LOG_KEY_SLI_POWER,     1, &btn, &wd, &ex) == ARCADE_KEY_PASSTHROUGH);
        CHECK(arcade_classify_key_event(LOG_KEY_POS_MODE_DIAL, 1, &btn, &wd, &ex) == ARCADE_KEY_PASSTHROUGH);
    }

    /* 6b. Hook behavior when Off / Armed / Active + Gameplay Latch -> Mini-DOOM movement */
    reset_host_env();
    u32 ev[8];
    /* Off -> 100% passthrough */
    make_key_ev(ev, LOG_KEY_TACT_UP, 1, 0u);
    CHECK(arcade_hook_key_event(ev) == 0u);
    CHECK(g_arcade_host_data.swallowed_events == 0u);

    /* Armed (still in Menu) -> 100% passthrough */
    g_arcade_host_data.mode  = ARCADE_MODE_DOOM3D;
    g_arcade_host_data.phase = ARCADE_PHASE_ARMED;
    CHECK(arcade_hook_key_event(ev) == 0u);

    /* Active in LiveView -> D-pad/Wheel SWALLOWED and drives Mini-DOOM movement! */
    arcade_scratch_t sc;
    memset(&sc, 0, sizeof(sc));
    arcade_scratch_init_mode(&sc, ARCADE_MODE_DOOM3D);
    g_arcade_host_data.phase       = ARCADE_PHASE_ACTIVE;
    g_arcade_host_data.ready_seq   = 1u;
    g_arcade_host_data.scratch_ptr = (u64)(uintptr_t)&sc;
    g_mock_sm  = 2u;
    g_mock_sid = 0u;
    g_mock_rec = 0u;

    i32 start_x = sc.doom.px_q12;
    u32 start_a = sc.doom.ang10;
    make_key_ev(ev, LOG_KEY_TACT_UP, 1, 0u);
    CHECK(arcade_hook_key_event(ev) == 1u); /* Swallowed! */
    make_key_ev(ev, LOG_DIAL_CTRL_SIGNED, 24, 0u);
    CHECK(arcade_hook_key_event(ev) == 1u); /* Swallowed! */
    make_key_ev(ev, LOG_KEY_TACT_ENTER, 1, 0u);
    CHECK(arcade_hook_key_event(ev) == 1u); /* Swallowed! */
    CHECK(g_arcade_host_data.swallowed_events == 3u);
    CHECK(g_arcade_host_data.hook_held == (AR_BTN_UP | AR_BTN_ACTION));
    CHECK(g_arcade_host_data.hook_wheel_accum == 1);

    /* Worker tick consumes latched input & moves/turns/fires Mini-DOOM! */
    CHECK(arcade_worker_step(&sc) == 1);
    CHECK(sc.doom.px_q12 != start_x);
    CHECK(sc.doom.ang10 != start_a);
    CHECK(sc.doom.flash_ticks == 4u);
    CHECK(g_arcade_host_data.hook_wheel_accum == 0);
    CHECK(g_arcade_host_data.hook_pressed_latch == 0u);

    /* Release UP & ENTER -> swallowed & clears hook_held */
    make_key_ev(ev, LOG_KEY_TACT_UP, 0, 0u);
    CHECK(arcade_hook_key_event(ev) == 1u);
    make_key_ev(ev, LOG_KEY_TACT_ENTER, 0, 0u);
    CHECK(arcade_hook_key_event(ev) == 1u);
    CHECK(g_arcade_host_data.hook_held == 0u);

    /* S1 / S2 / Power pass through without exiting */
    make_key_ev(ev, LOG_KEY_TACT_LOCK, 1, 0u);
    CHECK(arcade_hook_key_event(ev) == 0u && g_arcade_host_data.phase == ARCADE_PHASE_ACTIVE);
    make_key_ev(ev, LOG_KEY_TACT_CAP, 1, 0u);
    CHECK(arcade_hook_key_event(ev) == 0u && g_arcade_host_data.phase == ARCADE_PHASE_ACTIVE);
    make_key_ev(ev, LOG_KEY_TACT_POWER, 1, 0u);
    CHECK(arcade_hook_key_event(ev) == 0u && g_arcade_host_data.phase == ARCADE_PHASE_ACTIVE);

    /* MENU press -> PASS THROUGH + instant auto-exit + 2-frame wipe armed + worker preserves MENU reason! */
    u32 rdr_before = g_mock_redraws;
    make_key_ev(ev, LOG_KEY_TACT_MENU, 1, 0u);
    CHECK(arcade_hook_key_event(ev) == 0u);
    CHECK(g_arcade_host_data.mode == ARCADE_MODE_OFF);
    CHECK(g_arcade_host_data.phase == ARCADE_PHASE_OFF);
    CHECK(g_arcade_host_data.ready_seq == 0u);
    CHECK(g_arcade_host_data.wipe_frames == 2u);
    CHECK(g_arcade_host_data.exit_reason == ARCADE_EXIT_MENU_KEY);
    CHECK(g_mock_redraws > rdr_before);
    CHECK(arcade_worker_step(&sc) == 0);
    CHECK(g_arcade_host_data.exit_reason == ARCADE_EXIT_MENU_KEY);

    /* REC press -> PASS THROUGH + instant auto-exit */
    g_arcade_host_data.mode  = ARCADE_MODE_SNAKE;
    g_arcade_host_data.phase = ARCADE_PHASE_ACTIVE;
    g_arcade_host_data.ready_seq = 5u;
    g_arcade_host_data.exit_reason = ARCADE_EXIT_NONE;
    make_key_ev(ev, LOG_KEY_TACT_STARTSTOP, 1, 0u);
    CHECK(arcade_hook_key_event(ev) == 0u);
    CHECK(g_arcade_host_data.mode == ARCADE_MODE_OFF && g_arcade_host_data.exit_reason == ARCADE_EXIT_REC_START);
    CHECK(g_arcade_host_data.wipe_frames == 2u);

    /* PLAY press -> PASS THROUGH + instant auto-exit */
    g_arcade_host_data.mode  = ARCADE_MODE_BREAKOUT;
    g_arcade_host_data.phase = ARCADE_PHASE_ACTIVE;
    g_arcade_host_data.ready_seq = 7u;
    g_arcade_host_data.exit_reason = ARCADE_EXIT_NONE;
    make_key_ev(ev, LOG_KEY_TACT_PLAY, 1, 0u);
    CHECK(arcade_hook_key_event(ev) == 0u);
    CHECK(g_arcade_host_data.mode == ARCADE_MODE_OFF && g_arcade_host_data.exit_reason == ARCADE_EXIT_PLAYBACK);
    CHECK(g_arcade_host_data.wipe_frames == 2u);

    /* Non-LiveView screen safety fallback -> NEVER swallows! */
    g_arcade_host_data.mode  = ARCADE_MODE_DOOM3D;
    g_arcade_host_data.phase = ARCADE_PHASE_ACTIVE;
    g_arcade_host_data.ready_seq = 9u;
    g_mock_sid = 0x2E1u; /* Sony Menu open */
    make_key_ev(ev, LOG_KEY_TACT_UP, 1, 0u);
    CHECK(arcade_hook_key_event(ev) == 0u);
    CHECK(g_arcade_host_data.mode == ARCADE_MODE_OFF && g_arcade_host_data.exit_reason == ARCADE_EXIT_SCREEN_LEFT);
    return 0;
}

/* =========================================================================
 * Test 7: Ver. 2.01 CP Exposure Widget Hide/Restore (`hideCpWidget` 1 <-> 0)
 * ========================================================================= */
static int test_cp_widget_hide_and_restore(void) {
    arcade_scratch_t sc;
    u32 ev[8];

    /* 7a. ARMED in Menu (sid=0x2E1) -> NOT hidden; enter LiveView -> hideCpWidget(1)! */
    reset_host_env();
    memset(&sc, 0, sizeof(sc));
    g_mock_sid = 0x2E1u;
    CHECK(arcade_commit(ARCADE_ALIASES[ARCADE_MODE_DOOM3D]) == 1u);
    CHECK(arcade_worker_step(&sc) == 1);
    CHECK(g_arcade_host_data.phase == ARCADE_PHASE_ARMED);
    CHECK(g_mock_cp_hidden == 0u && g_mock_cp_hide_calls == 0u);

    g_mock_sid = 0u; /* Exit Menu -> LiveView */
    CHECK(arcade_worker_step(&sc) == 1);
    CHECK(g_arcade_host_data.phase == ARCADE_PHASE_ACTIVE);
    CHECK(g_arcade_host_data.cp_widget_hidden == 1u);
    CHECK(g_mock_cp_hidden == 1u && g_mock_cp_hide_calls == 1u && g_mock_cp_show_calls == 0u);

    /* Extra ACTIVE ticks stay idempotent (0 redundant hideCpWidget calls!) */
    CHECK(arcade_worker_step(&sc) == 1);
    CHECK(g_mock_cp_hide_calls == 1u && g_mock_cp_hidden == 1u);

    /* 7b. MENU press via key-guard hook unconditionally restores hideCpWidget(0)! */
    make_key_ev(ev, LOG_KEY_TACT_MENU, 1, 0u);
    CHECK(arcade_hook_key_event(ev) == 0u);
    CHECK(g_mock_cp_hidden == 0u && g_mock_cp_show_calls == 1u);
    CHECK(g_arcade_host_data.cp_widget_hidden == 0u);

    /* 7c. REC key press restores hideCpWidget(0) */
    g_arcade_host_data.mode = ARCADE_MODE_DOOM3D;
    g_arcade_host_data.phase = ARCADE_PHASE_ACTIVE;
    g_arcade_host_data.ready_seq = 1u;
    CHECK(arcade_worker_step(&sc) == 1);
    CHECK(g_mock_cp_hidden == 1u);
    make_key_ev(ev, LOG_KEY_TACT_STARTSTOP, 1, 0u);
    CHECK(arcade_hook_key_event(ev) == 0u);
    CHECK(g_mock_cp_hidden == 0u && g_arcade_host_data.cp_widget_hidden == 0u);

    /* 7d. PLAY key press restores hideCpWidget(0) */
    g_arcade_host_data.mode = ARCADE_MODE_SNAKE;
    g_arcade_host_data.phase = ARCADE_PHASE_ACTIVE;
    g_arcade_host_data.ready_seq = 1u;
    CHECK(arcade_worker_step(&sc) == 1);
    CHECK(g_mock_cp_hidden == 1u);
    make_key_ev(ev, LOG_KEY_TACT_PLAY, 1, 0u);
    CHECK(arcade_hook_key_event(ev) == 0u);
    CHECK(g_mock_cp_hidden == 0u && g_arcade_host_data.cp_widget_hidden == 0u);

    /* 7e. is_menu_open() != 0 (sid=0x2E1) in OffBitmap render hook restores hideCpWidget(0)! */
    g_arcade_host_data.mode = ARCADE_MODE_DOOM3D;
    g_arcade_host_data.phase = ARCADE_PHASE_ACTIVE;
    g_arcade_host_data.ready_seq = 1u;
    g_arcade_host_data.scratch_ptr = (u64)(uintptr_t)&sc;
    CHECK(arcade_worker_step(&sc) == 1);
    CHECK(g_mock_cp_hidden == 1u);
    g_mock_sid = 0x2E1u;
    CHECK(arcade_render_offbitmap(NULL, 0u, 0u, 0u, 0u, 2u) == 0u);
    CHECK(g_mock_cp_hidden == 0u && g_arcade_host_data.cp_widget_hidden == 0u);
    CHECK(g_arcade_host_data.mode == ARCADE_MODE_OFF);
    g_mock_sid = 0u;

    /* 7f. Commit Off restores hideCpWidget(0) */
    g_arcade_host_data.mode = ARCADE_MODE_BREAKOUT;
    g_arcade_host_data.phase = ARCADE_PHASE_ACTIVE;
    g_arcade_host_data.ready_seq = 1u;
    CHECK(arcade_worker_step(&sc) == 1);
    CHECK(g_mock_cp_hidden == 1u);
    CHECK(arcade_commit(ARCADE_ALIASES[ARCADE_MODE_OFF]) == 1u);
    CHECK(g_mock_cp_hidden == 0u && g_arcade_host_data.cp_widget_hidden == 0u);

    /* 7g. L38 shutdown != 0 (arcade_teardown_sync) unconditionally restores hideCpWidget(0)! */
    g_arcade_host_data.mode = ARCADE_MODE_DOOM3D;
    g_arcade_host_data.phase = ARCADE_PHASE_ACTIVE;
    g_arcade_host_data.ready_seq = 1u;
    g_arcade_host_data.scratch_ptr = 0ULL;
    CHECK(arcade_worker_step(&sc) == 1);
    CHECK(g_mock_cp_hidden == 1u);
    arcade_teardown_sync();
    CHECK(g_arcade_host_data.shutdown == 1u);
    CHECK(g_mock_cp_hidden == 0u && g_arcade_host_data.cp_widget_hidden == 0u);

    /* 7h. Pre-hidden orig != 0 (Sony / Digital Slate already hid CP widget) is preserved untouched! */
    reset_host_env();
    g_mock_cp_orig = 1u;
    g_mock_cp_hidden = 1u;
    g_arcade_host_data.mode = ARCADE_MODE_DOOM3D;
    g_arcade_host_data.phase = ARCADE_PHASE_ACTIVE;
    g_arcade_host_data.ready_seq = 1u;
    CHECK(arcade_worker_step(&sc) == 1);
    CHECK(g_mock_cp_hide_calls == 0u && g_mock_cp_show_calls == 0u && g_mock_cp_hidden == 1u);
    arcade_teardown_sync();
    CHECK(g_mock_cp_hide_calls == 0u && g_mock_cp_show_calls == 0u && g_mock_cp_hidden == 1u);
    return 0;
}

#if defined(__aarch64__) && defined(__linux__) && defined(ARCD_HAS_CAVE_BYTES)
static u32 g_a64_cave_key_calls   = 0u;
static u32 g_a64_cave_touch_calls = 0u;

static u32 a64_fake_key_hook(void *a0, u64 a1, const void *a2, u32 kind) {
    if (kind == 1u) g_a64_cave_touch_calls++;
    else            g_a64_cave_key_calls++;
    return arcade_hook_event(a0, a1, a2, kind);
}

static int run_real_aarch64_cave_exec_test(void) {
    /* Map synthetic appFw arena containing:
     *   - Real compiled AP RX cave bytes @ +0x01655400 (ARCD_CAVE_VA)
     *   - Synthetic stock 0x01E7A054 target stub returning 0xE7A05401 (verifies x0..x3 preserved!)
     *   - LEAF_VA + 0xA8 @ +0x05A98180 -> synthetic pb_block + 0x40
     * Executes REAL compiled ARM64 machine code on Cortex-A53 under WSL2 QEMU AArch64! */
    const size_t arena_sz = 0x05B00000UL;
    uint8_t *arena = (uint8_t *)mmap(NULL, arena_sz, PROT_READ | PROT_WRITE,
                                     MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0);
    if (arena == MAP_FAILED) return 1;

    uint8_t *blk = (uint8_t *)mmap(NULL, 4096UL, PROT_READ | PROT_WRITE,
                                   MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (blk == MAP_FAILED) { munmap(arena, arena_sz); return 1; }

    /* Synthetic 0x01E7A054 target stub: returns 0xE7A05401 iff x0 == 0x5678 && w2 == 0 && w3 == 0x2A,
     * else returns 0xBAD00000 (proving ALL 4 argument registers survive passthrough intact!). */
    uint32_t stub_dispatch_full[11] = {
        0xD28ACF09u, /* [0]  movz x9, #0x5678 */
        0xEB09001Fu, /* [1]  cmp  x0, x9 */
        0x540000E1u, /* [2]  b.ne .bad (+28 -> [9]) */
        0x350000C2u, /* [3]  cbnz w2, .bad (+24 -> [9]) */
        0x7100A87Fu, /* [4]  cmp  w3, #0x2A */
        0x54000081u, /* [5]  b.ne .bad (+16 -> [9]) */
        0x528A8020u, /* [6]  movz w0, #0x5401 */
        0x72BCF400u, /* [7]  movk w0, #0xE7A0, lsl #16 -> 0xE7A05401 */
        0xD65F03C0u, /* [8]  ret */
        0x52B75A00u, /* [9]  .bad: movz w0, #0xBAD0, lsl #16 */
        0xD65F03C0u, /* [10] ret */
    };

    /* Synthetic 0x01794F30 touch_prep stub: returns 0 iff x0 == 0x9ABC && w1 == 0x270 && x2 != 0 */
    uint32_t stub_touch_prep[9] = {
        0xD2935789u, /* [0] movz x9, #0x9ABC */
        0xEB09001Fu, /* [1] cmp  x0, x9 */
        0x540000A1u, /* [2] b.ne .tbad (+20 -> [7]) */
        0x7109C03Fu, /* [3] cmp  w1, #0x270 */
        0x54000061u, /* [4] b.ne .tbad (+12 -> [7]) */
        0xB4000042u, /* [5] cbz  x2, .tbad (+8 -> [7]) */
        0x52800000u, /* [6] movz w0, #0 */
        0xD65F03C0u, /* [7] ret (NOTE: moved .tbad below) */
        0xD65F03C0u,
    };
    stub_touch_prep[2] = 0x540000A1u; /* -> [7] */
    stub_touch_prep[4] = 0x54000061u; /* -> [7] */
    stub_touch_prep[5] = 0xB4000042u; /* -> [7] */
    stub_touch_prep[7] = 0xD65F03C0u;
    uint32_t stub_touch_ok[9] = {
        0xD2935789u, /* [0] movz x9, #0x9ABC */
        0xEB09001Fu, /* [1] cmp  x0, x9 */
        0x540000A1u, /* [2] b.ne +20 -> [7] */
        0x7109C03Fu, /* [3] cmp  w1, #0x270 */
        0x54000061u, /* [4] b.ne +12 -> [7] */
        0x52800000u, /* [5] movz w0, #0 */
        0xD65F03C0u, /* [6] ret */
        0x528000E0u, /* [7] movz w0, #7 (bad args sentinel) */
        0xD65F03C0u, /* [8] ret */
    };
    (void)stub_touch_prep;

    memcpy(arena + ARCD_CAVE_VA, ARCD_CAVE_BYTES, sizeof(ARCD_CAVE_BYTES));
    memcpy(arena + ARCD_TARGET_KEY_VA, stub_dispatch_full, sizeof(stub_dispatch_full));
    memcpy(arena + ARCD_TARGET_TOUCH_VA, stub_touch_ok, sizeof(stub_touch_ok));

    struct arcade_hdr *hdr = (struct arcade_hdr *)blk;
    hdr->magic      = ARCADE_MAGIC;
    hdr->version    = ARCADE_VERSION;
    hdr->base       = (u64)(uintptr_t)arena;
    hdr->data       = (u64)(uintptr_t)&g_arcade_host_data;
    hdr->e_avail    = 0x40u;
    hdr->e_key_hook = 0x100u;

    /* +0x100: ldr x16, .+8 ; br x16 ; .quad &a64_fake_key_hook */
    uint32_t j_key[2] = { 0x58000050u, 0xD61F0200u };
    uint64_t p_key    = (uint64_t)(uintptr_t)&a64_fake_key_hook;
    memcpy(blk + 0x100u, j_key, 8u);
    memcpy(blk + 0x108u, &p_key, 8u);

    /* Wire LEAF_VA + 0xA8 (0x05A980D8 + 0xA8 = 0x05A98180) -> blk + 0x40 */
    uint64_t avail_ptr = (uint64_t)(uintptr_t)(blk + 0x40u);
    memcpy(arena + 0x05A98180UL, &avail_ptr, 8u);

    if (mprotect(arena + (ARCD_CAVE_VA & ~0xFFFUL), 0x1000UL, PROT_READ | PROT_EXEC) != 0 ||
        mprotect(arena + (ARCD_TARGET_KEY_VA & ~0xFFFUL), 0x1000UL, PROT_READ | PROT_EXEC) != 0 ||
        mprotect(arena + (ARCD_TARGET_TOUCH_VA & ~0xFFFUL), 0x1000UL, PROT_READ | PROT_EXEC) != 0 ||
        mprotect(blk, 4096UL, PROT_READ | PROT_EXEC) != 0) {
        munmap(blk, 4096UL);
        munmap(arena, arena_sz);
        return 1;
    }
    __builtin___clear_cache((char *)(arena + ARCD_CAVE_VA), (char *)(arena + ARCD_CAVE_VA + sizeof(ARCD_CAVE_BYTES)));
    __builtin___clear_cache((char *)(arena + ARCD_TARGET_KEY_VA), (char *)(arena + ARCD_TARGET_KEY_VA + sizeof(stub_dispatch_full)));
    __builtin___clear_cache((char *)(arena + ARCD_TARGET_TOUCH_VA), (char *)(arena + ARCD_TARGET_TOUCH_VA + sizeof(stub_touch_ok)));
    __builtin___clear_cache((char *)blk, (char *)(blk + 4096UL));

    typedef u32 (*key_guard_fn)(void *, void *, u32, u32);
    key_guard_fn fn_key = (key_guard_fn)(uintptr_t)(arena + ARCD_TRAMP_KEY_VA);

    reset_host_env();
    g_a64_cave_key_calls = 0u;
    u32 ev[8];

    /* 1. Off (mode == 0): 100% fast-path passthrough, 0 calls to hook! */
    make_key_ev(ev, LOG_KEY_TACT_UP, 1, 0u);
    CHECK(fn_key((void *)0x5678, ev, 0u, 0x2Au) == 0xE7A05401u);
    make_key_ev(ev, LOG_DIAL_CTRL_SIGNED, 24, 0u);
    CHECK(fn_key((void *)0x5678, ev, 0u, 0x2Au) == 0xE7A05401u);
    CHECK(g_a64_cave_key_calls == 0u);

    /* 2. Armed (phase == 1, still in Menu): 100% fast-path passthrough, 0 calls! */
    g_arcade_host_data.mode  = ARCADE_MODE_DOOM3D;
    g_arcade_host_data.phase = ARCADE_PHASE_ARMED;
    make_key_ev(ev, LOG_KEY_TACT_UP, 1, 0u);
    CHECK(fn_key((void *)0x5678, ev, 0u, 0x2Au) == 0xE7A05401u);
    CHECK(g_a64_cave_key_calls == 0u);

    /* 3. Active (mode == DOOM3D, phase == ACTIVE): SWALLOW D-pad/Action/Dials/Camera keys! */
    g_arcade_host_data.phase     = ARCADE_PHASE_ACTIVE;
    g_arcade_host_data.ready_seq = 1u;
    g_mock_sm  = 2u;
    g_mock_sid = 0u;
    g_mock_rec = 0u;

    const u32 swallow_keys[] = {
        LOG_KEY_TACT_UP, LOG_KEY_TACT_DOWN, LOG_KEY_TACT_LEFT, LOG_KEY_TACT_RIGHT,
        LOG_KEY_TACT_ENTER, LOG_KEY_TACT_CUSTOM, LOG_KEY_TACT_CUSTOM2, LOG_KEY_TACT_DELETE,
        LOG_KEY_TACT_DISP, LOG_KEY_TACT_ISO, LOG_KEY_TACT_DRIVE, LOG_KEY_TACT_WB,
        LOG_KEY_TACT_FN, LOG_KEY_TACT_AEL, LOG_KEY_RELEASE_AFON,
        LOG_DIAL_KURU_LEFT, LOG_DIAL_KURU_RIGHT, LOG_DIAL_REAR_SIGNED,
        LOG_DIAL_FRONT_SIGNED, LOG_DIAL_CTRL_SIGNED
    };
    for (size_t i = 0u; i < sizeof(swallow_keys) / sizeof(swallow_keys[0]); i++) {
        make_key_ev(ev, swallow_keys[i], 1, 0u);
        CHECK(fn_key((void *)0x5678, ev, 0u, 0x2Au) == 0u); /* SWALLOWED (stock stub NOT called)! */
    }
    CHECK(g_a64_cave_key_calls == (u32)(sizeof(swallow_keys) / sizeof(swallow_keys[0])));
    CHECK(g_arcade_host_data.swallowed_events == (u32)(sizeof(swallow_keys) / sizeof(swallow_keys[0])));
    CHECK((g_arcade_host_data.hook_held & (AR_BTN_UP | AR_BTN_DOWN | AR_BTN_LEFT | AR_BTN_RIGHT | AR_BTN_ACTION)) ==
          (AR_BTN_UP | AR_BTN_DOWN | AR_BTN_LEFT | AR_BTN_RIGHT | AR_BTN_ACTION));

    /* 4. S1 / S2 / Power pass through stock stub 0xE7A05401 while Active! */
    make_key_ev(ev, LOG_KEY_TACT_LOCK, 1, 0u);
    CHECK(fn_key((void *)0x5678, ev, 0u, 0x2Au) == 0xE7A05401u);
    make_key_ev(ev, LOG_KEY_TACT_CAP, 1, 0u);
    CHECK(fn_key((void *)0x5678, ev, 0u, 0x2Au) == 0xE7A05401u);
    make_key_ev(ev, LOG_KEY_TACT_POWER, 1, 0u);
    CHECK(fn_key((void *)0x5678, ev, 0u, 0x2Au) == 0xE7A05401u);
    CHECK(g_arcade_host_data.phase == ARCADE_PHASE_ACTIVE);

    /* 5. MENU / REC / PLAY pass through stock stub 0xE7A05401 AND auto-exit cleanly! */
    make_key_ev(ev, LOG_KEY_TACT_MENU, 1, 0u);
    CHECK(fn_key((void *)0x5678, ev, 0u, 0x2Au) == 0xE7A05401u);
    CHECK(g_arcade_host_data.mode == ARCADE_MODE_OFF && g_arcade_host_data.exit_reason == ARCADE_EXIT_MENU_KEY);
    /* Subsequent D-pad immediately returns to 0-call fast-path passthrough! */
    u32 calls_after_menu = g_a64_cave_key_calls;
    make_key_ev(ev, LOG_KEY_TACT_UP, 1, 0u);
    CHECK(fn_key((void *)0x5678, ev, 0u, 0x2Au) == 0xE7A05401u);
    CHECK(g_a64_cave_key_calls == calls_after_menu);

    /* Re-arm ACTIVE & verify REC and PLAY */
    g_arcade_host_data.mode  = ARCADE_MODE_DOOM3D;
    g_arcade_host_data.phase = ARCADE_PHASE_ACTIVE;
    make_key_ev(ev, LOG_KEY_TACT_STARTSTOP, 1, 0u);
    CHECK(fn_key((void *)0x5678, ev, 0u, 0x2Au) == 0xE7A05401u);
    CHECK(g_arcade_host_data.mode == ARCADE_MODE_OFF && g_arcade_host_data.exit_reason == ARCADE_EXIT_REC_START);

    g_arcade_host_data.mode  = ARCADE_MODE_DOOM3D;
    g_arcade_host_data.phase = ARCADE_PHASE_ACTIVE;
    make_key_ev(ev, LOG_KEY_TACT_PLAY, 1, 0u);
    CHECK(fn_key((void *)0x5678, ev, 0u, 0x2Au) == 0xE7A05401u);
    CHECK(g_arcade_host_data.mode == ARCADE_MODE_OFF && g_arcade_host_data.exit_reason == ARCADE_EXIT_PLAYBACK);

    /* 6. L38 shutdown == 1 OR restored LEAF_VA+0xA8 == 0 -> 0-call fast-path passthrough! */
    g_arcade_host_data.mode     = ARCADE_MODE_DOOM3D;
    g_arcade_host_data.phase    = ARCADE_PHASE_ACTIVE;
    g_arcade_host_data.shutdown = 1u;
    u32 calls_before_l38 = g_a64_cave_key_calls;
    make_key_ev(ev, LOG_KEY_TACT_UP, 1, 0u);
    CHECK(fn_key((void *)0x5678, ev, 0u, 0x2Au) == 0xE7A05401u);
    CHECK(g_a64_cave_key_calls == calls_before_l38);

    g_arcade_host_data.shutdown = 0u;
    uint64_t zero_ptr = 0ULL;
    memcpy(arena + 0x05A98180UL, &zero_ptr, 8u);
    CHECK(fn_key((void *)0x5678, ev, 0u, 0x2Au) == 0xE7A05401u);
    CHECK(g_a64_cave_key_calls == calls_before_l38);

    /* 7. Real AArch64 tramp_arcade_touch_guard (0x270 raw touch swallow vs Off fast-path) */
    {
        typedef u32 (*touch_guard_fn)(void *, u32, const void *);
        touch_guard_fn fn_touch = (touch_guard_fn)(uintptr_t)(arena + ARCD_TRAMP_TOUCH_VA);
        u8 pkt[32];
        memset(pkt, 0, sizeof(pkt));
        *(u32 *)(pkt + 0x00u) = 0x270u;
        *(ar_i16 *)(pkt + 0x04u) = 220; /* raw_y */
        *(ar_i16 *)(pkt + 0x06u) = 310; /* raw_x */
        *(u32 *)(pkt + 0x08u) = 1u;     /* PRESS */
        *(u32 *)(pkt + 0x10u) = 0u;     /* slot 0 */

        /* Restore LEAF_VA+0xA8 and check Off fast-path (0 C calls, stock stub returns 0) */
        memcpy(arena + 0x05A98180UL, &avail_ptr, 8u);
        reset_host_env();
        g_a64_cave_touch_calls = 0u;
        CHECK(fn_touch((void *)0x9ABC, 0x270u, pkt) == 0u);
        CHECK(g_a64_cave_touch_calls == 0u);

        /* Active gameplay: 0x270 touch is captured & returns 1 (suppresses LiveView Touch Shutter/AF!) */
        g_arcade_host_data.mode  = ARCADE_MODE_DOOM3D;
        g_arcade_host_data.phase = ARCADE_PHASE_ACTIVE;
        CHECK(fn_touch((void *)0x9ABC, 0x270u, pkt) == 1u);
        CHECK(g_a64_cave_touch_calls == 1u);
        CHECK(g_arcade_host_data.touch_tr.pri_down == 1u);
        CHECK(g_arcade_host_data.touch_tr.pri_x == 310 && g_arcade_host_data.touch_tr.pri_y == 220);

        /* Non-0x270 key_id at touch_prep fast-paths straight to stock stub without calling C! */
        CHECK(fn_touch((void *)0x9ABC, 0x0002u, pkt) == 7u);
        CHECK(g_a64_cave_touch_calls == 1u);
    }

    munmap(blk, 4096UL);
    munmap(arena, arena_sz);
    printf("REAL AArch64 CAVE EXEC VERIFIED (0x%08lx -> 0x%08lx, D-pad/Wheel swallow + MENU/REC/PLAY/S1/S2/Power passthrough + Off/L38 0-call fast-path)\n",
           (unsigned long)ARCD_CAVE_VA, (unsigned long)ARCD_TARGET_KEY_VA);
    return 0;
}
#endif

/* =========================================================================
 * Test 8: Gated Speaker SFX (`adf_sys_request`) + Silent Mode / Mute Safety
 * ========================================================================= */
static int test_sfx_hardware_gate_and_mute(void) {
    /* 8a. Exhaustive pure audio safety gate verification */
    for (u32 cue = AR_SFX_SHOT; cue <= AR_SFX_HURT; cue++) {
        u32 kid = arcade_sfx_cue_to_kind(cue);
        CHECK(kid >= 2u && kid <= 6u);
        /* Silent Mode ON -> ALWAYS muted! */
        CHECK(arcade_sfx_kind_allowed(AR_SILENT_ON, AR_ASIG_ON, 0u, kid) == 0u);
        /* Audio Signals OFF -> ALWAYS muted! */
        CHECK(arcade_sfx_kind_allowed(AR_SILENT_OFF, AR_ASIG_OFF, 0u, kid) == 0u);
        /* User Mute ON -> ALWAYS muted! */
        CHECK(arcade_sfx_kind_allowed(AR_SILENT_OFF, AR_ASIG_ON, 1u, kid) == 0u);
        /* Silent Mode OFF + Audio Signals ON + Unmuted -> audible! */
        CHECK(arcade_sfx_kind_allowed(AR_SILENT_OFF, AR_ASIG_ON, 0u, kid) == 1u);
    }
    /* Shutter-only vs Other-only signal channel gating */
    CHECK(arcade_sfx_kind_allowed(AR_SILENT_OFF, AR_ASIG_SHUTTER_ONLY, 0u, 2u) == 1u);
    CHECK(arcade_sfx_kind_allowed(AR_SILENT_OFF, AR_ASIG_SHUTTER_ONLY, 0u, 4u) == 0u);
    CHECK(arcade_sfx_kind_allowed(AR_SILENT_OFF, AR_ASIG_OTHER_ONLY,   0u, 2u) == 0u);
    CHECK(arcade_sfx_kind_allowed(AR_SILENT_OFF, AR_ASIG_OTHER_ONLY,   0u, 4u) == 1u);

    /* 8b. End-to-end worker SFX dispatch, rate-limit, Silent Mode & User Mute */
    reset_host_env();
    arcade_scratch_t sc;
    memset(&sc, 0, sizeof(sc));
    arcade_scratch_init_mode(&sc, ARCADE_MODE_DOOM3D);
    g_arcade_host_data.mode        = ARCADE_MODE_DOOM3D;
    g_arcade_host_data.phase       = ARCADE_PHASE_ACTIVE;
    g_arcade_host_data.ready_seq   = 1u;
    g_arcade_host_data.scratch_ptr = (u64)(uintptr_t)&sc;
    g_mock_sm     = 2u;
    g_mock_sid    = 0u;
    g_mock_rec    = 0u;
    g_mock_silent = AR_SILENT_OFF;
    g_mock_asig   = AR_ASIG_ON;

    /* Fire Shotgun -> invokes adf_sys_request with KindID 2 (BEEP_ID_SHA) */
    g_mock_inp.held    = AR_BTN_ACTION;
    g_mock_inp.pressed = AR_BTN_ACTION;
    CHECK(arcade_worker_step(&sc) == 1);
    CHECK(g_mock_sfx_calls == 1u && g_mock_last_sfx_kind == 2u);
    CHECK(g_arcade_host_data.sfx_calls == 1u);

    /* Release & wait out weapon + SFX cooldown, then enable Silent Mode ON -> strictly muted! */
    g_mock_inp.held = 0u; g_mock_inp.pressed = 0u;
    for (u32 t = 0u; t < 16u; t++) CHECK(arcade_worker_step(&sc) == 1);
    g_mock_silent = AR_SILENT_ON;
    g_mock_inp.held    = AR_BTN_ACTION;
    g_mock_inp.pressed = AR_BTN_ACTION;
    CHECK(arcade_worker_step(&sc) == 1);
    CHECK(g_mock_sfx_calls == 1u && g_arcade_host_data.sfx_muted_skips == 1u);

    /* Restore Silent Mode OFF, toggle User Mute via Fn -> strictly muted! */
    g_mock_silent = AR_SILENT_OFF;
    g_mock_inp.held = 0u; g_mock_inp.pressed = 0u;
    for (u32 t = 0u; t < 16u; t++) CHECK(arcade_worker_step(&sc) == 1);
    g_mock_inp.held = AR_BTN_MUTE; g_mock_inp.pressed = AR_BTN_MUTE;
    CHECK(arcade_worker_step(&sc) == 1);
    CHECK(sc.doom.sfx_muted == 1u);
    g_mock_inp.held = AR_BTN_ACTION; g_mock_inp.pressed = AR_BTN_ACTION;
    CHECK(arcade_worker_step(&sc) == 1);
    CHECK(g_mock_sfx_calls == 1u && g_arcade_host_data.sfx_muted_skips == 2u);
    return 0;
}

/* =========================================================================
 * Test 9: Wave 40 Non-DOOM Arcade Polish (Rain, Snake, Breakout + Unified SFX)
 * ========================================================================= */
static u32 count_active_sparks(const ar_spark_t *sp, u32 cap) {
    u32 n = 0u;
    for (u32 i = 0u; i < cap; i++) if (sp[i].life > 0u) n++;
    return n;
}

static int test_all_games_polish_and_sfx(void) {
    arcade_scratch_t sc;
    arcade_input_t inp;

    /* 9a. Digital Rain (Mode 2) & Rain Over LiveView (Mode 3): Surge, Palette, Sparks & Worker SFX */
    reset_host_env();
    memset(&sc, 0, sizeof(sc));
    arcade_scratch_init_mode(&sc, ARCADE_MODE_RAIN_BLACK);
    g_arcade_host_data.mode        = ARCADE_MODE_RAIN_BLACK;
    g_arcade_host_data.phase       = ARCADE_PHASE_ACTIVE;
    g_arcade_host_data.ready_seq   = 1u;
    g_arcade_host_data.scratch_ptr = (u64)(uintptr_t)&sc;
    g_mock_sm = 2u; g_mock_sid = 0u; g_mock_rec = 0u;
    g_mock_silent = AR_SILENT_OFF; g_mock_asig = AR_ASIG_ON;

    /* Speed up -> KindID 4 (FOCUSLOCK) */
    g_mock_inp.held = AR_BTN_UP; g_mock_inp.pressed = AR_BTN_UP;
    CHECK(arcade_worker_step(&sc) == 1);
    CHECK(sc.rain.speed_mul == 3u && g_mock_sfx_calls == 1u && g_mock_last_sfx_kind == 4u);

    /* Wait out 4-tick SFX cooldown, then Data Surge -> KindID 2 (SHA) + wave + sparks! */
    g_mock_inp.held = 0u; g_mock_inp.pressed = 0u;
    for (u32 t = 0u; t < 5u; t++) CHECK(arcade_worker_step(&sc) == 1);
    g_mock_inp.held = AR_BTN_ACTION; g_mock_inp.pressed = AR_BTN_ACTION;
    CHECK(arcade_worker_step(&sc) == 1);
    CHECK(sc.rain.surge_ticks == 18u && sc.rain.surge_count == 1u && sc.rain.wave_y > 0);
    CHECK(count_active_sparks(sc.rain.sparks, AR_MAX_SPARKS) >= 8u);
    CHECK(g_mock_sfx_calls == 2u && g_mock_last_sfx_kind == 2u);

    /* Wait out cooldown, then DISP palette cycle -> KindID 3 (KASHA) */
    g_mock_inp.held = 0u; g_mock_inp.pressed = 0u;
    for (u32 t = 0u; t < 5u; t++) CHECK(arcade_worker_step(&sc) == 1);
    g_mock_inp.held = AR_BTN_MAP; g_mock_inp.pressed = AR_BTN_MAP;
    CHECK(arcade_worker_step(&sc) == 1);
    CHECK(sc.rain.palette == 1u && g_mock_sfx_calls == 3u && g_mock_last_sfx_kind == 3u);

    /* Toggle Fn mute -> subsequent surge muted cleanly! */
    g_mock_inp.held = 0u; g_mock_inp.pressed = 0u;
    for (u32 t = 0u; t < 5u; t++) CHECK(arcade_worker_step(&sc) == 1);
    g_mock_inp.held = AR_BTN_MUTE; g_mock_inp.pressed = AR_BTN_MUTE;
    CHECK(arcade_worker_step(&sc) == 1);
    CHECK(sc.rain.sfx_muted == 1u);
    g_mock_inp.held = AR_BTN_ACTION; g_mock_inp.pressed = AR_BTN_ACTION;
    CHECK(arcade_worker_step(&sc) == 1);
    CHECK(g_mock_sfx_calls == 3u && g_arcade_host_data.sfx_muted_skips == 1u);

    /* Mode 3 Rain Over LiveView also dispatches worker SFX when unmuted */
    g_arcade_host_data.mode = ARCADE_MODE_RAIN_LIVE;
    sc.rain.sfx_muted = 0u;
    g_arcade_host_data.sfx_cooldown = 0u;
    g_mock_inp.held = AR_BTN_ACTION; g_mock_inp.pressed = AR_BTN_ACTION;
    CHECK(arcade_worker_step(&sc) == 1);
    CHECK(g_mock_sfx_calls == 4u && g_mock_last_sfx_kind == 2u);

    /* 9b. Cinema Snake (Mode 4): Combo, Golden Bonus Reel, CRT Toggle, Sparks, HUD & Worker SFX */
    reset_host_env();
    memset(&sc, 0, sizeof(sc));
    arcade_scratch_init_mode(&sc, ARCADE_MODE_SNAKE);
    g_arcade_host_data.mode        = ARCADE_MODE_SNAKE;
    g_arcade_host_data.phase       = ARCADE_PHASE_ACTIVE;
    g_arcade_host_data.ready_seq   = 1u;
    g_arcade_host_data.scratch_ptr = (u64)(uintptr_t)&sc;
    g_mock_sm = 2u; g_mock_sid = 0u; g_mock_rec = 0u;
    g_mock_silent = AR_SILENT_OFF; g_mock_asig = AR_ASIG_ON;

    /* Eat 1st apple via worker -> +10, combo=1, KindID 4 (FOCUSLOCK), sparks! */
    sc.snake.food_x = (u8)(sc.snake.body_x[0] + 1u);
    sc.snake.food_y = sc.snake.body_y[0];
    sc.snake.step_cnt = (u8)(sc.snake.step_div - 1u);
    CHECK(arcade_worker_step(&sc) == 1);
    CHECK(sc.snake.score == 10u && sc.snake.combo == 1u && sc.snake.eat_flash_ticks > 0u);
    CHECK(count_active_sparks(sc.snake.sparks, AR_MAX_SPARKS) >= 8u);
    CHECK(g_mock_sfx_calls == 1u && g_mock_last_sfx_kind == 4u);

    /* Wait cooldown & eat 2nd apple inside combo window -> +20 (score=30), SPEED UP -> KindID 5 (RECSTART)! */
    for (u32 t = 0u; t < 4u; t++) {
        sc.snake.step_cnt = 0u;
        CHECK(arcade_worker_step(&sc) == 1);
    }
    sc.snake.food_x = (u8)(sc.snake.body_x[0] + 1u);
    sc.snake.food_y = sc.snake.body_y[0];
    sc.snake.step_cnt = (u8)(sc.snake.step_div - 1u);
    CHECK(arcade_worker_step(&sc) == 1);
    CHECK(sc.snake.score == 30u && sc.snake.combo == 2u && sc.snake.step_div == 4u);
    CHECK(sc.snake.msg_code == AR_BANNER_SPEED_UP);
    CHECK(g_mock_sfx_calls == 2u && g_mock_last_sfx_kind == 5u);

    /* Eat 3 more apples -> spawns Golden Bonus Reel on 5th apple! */
    memset(&inp, 0, sizeof(inp));
    for (u32 k = 0u; k < 3u; k++) {
        sc.snake.food_x = (u8)(sc.snake.body_x[0] + 1u);
        sc.snake.food_y = sc.snake.body_y[0];
        sc.snake.step_cnt = (u8)(sc.snake.step_div - 1u);
        arcade_scratch_step(&sc, ARCADE_MODE_SNAKE, &inp);
    }
    CHECK(sc.snake.apples_eaten == 5u && sc.snake.bonus_active == 1u && sc.snake.bonus_ticks == 150u);

    /* Eat Golden Bonus Reel -> +50 pts, GOLD REEL banner, AR_SFX_KILL! */
    u32 score_before_gold = sc.snake.score;
    sc.snake.bonus_x = (u8)(sc.snake.body_x[0] + 1u);
    sc.snake.bonus_y = sc.snake.body_y[0];
    sc.snake.step_cnt = (u8)(sc.snake.step_div - 1u);
    arcade_scratch_step(&sc, ARCADE_MODE_SNAKE, &inp);
    CHECK(sc.snake.bonus_active == 0u && sc.snake.score == score_before_gold + 50u);
    CHECK(sc.snake.msg_code == AR_BANNER_GOLD_REEL && sc.snake.sfx_pending == AR_SFX_KILL);

    /* Render 640x480 RGBA4444 & 1024x768 ABGR8888 Snake with metallic STBAR + sparks + canary */
    {
        u16 *fb = alloc_fb16(640u, 480u, 0x0000u);
        CHECK(fb != NULL);
        CHECK(arcade_scratch_render(&sc, ARCADE_MODE_SNAKE, fb, 640u, 480u, 640u, 1u) == 1u);
        CHECK(check_fb16_canary(fb, 640u, 480u) == 1);
        u32 diffs = 0u;
        for (u32 i = 1u; i < 640u * 480u; i++) if (fb[i] != fb[i - 1u]) diffs++;
        CHECK(diffs > 1500u);
        free_fb16(fb);

        u32 *fb32 = alloc_fb32(1024u, 768u, 0u);
        CHECK(fb32 != NULL);
        CHECK(arcade_scratch_render(&sc, ARCADE_MODE_SNAKE, fb32, 1024u, 768u, 1024u, 2u) == 1u);
        CHECK(check_fb32_canary(fb32, 1024u, 768u) == 1);
        free_fb32(fb32);
    }

    /* Wall crash via worker -> KindID 6 (RECSTOP) + pain flash! */
    sc.snake.body_x[0] = (u8)(AR_SNAKE_W - 1u);
    sc.snake.dir = AR_SNAKE_DIR_RIGHT;
    sc.snake.next_dir = AR_SNAKE_DIR_RIGHT;
    sc.snake.step_cnt = (u8)(sc.snake.step_div - 1u);
    g_arcade_host_data.sfx_cooldown = 0u;
    CHECK(arcade_worker_step(&sc) == 1);
    CHECK(sc.snake.game_over == 1u && sc.snake.pain_ticks > 0u);
    CHECK(g_mock_sfx_calls == 3u && g_mock_last_sfx_kind == 6u);

    /* 9c. Lens Breakout (Mode 5): 2-Hit Titanium Armor Bricks, Power-Ups, Ball Trail & Worker SFX */
    reset_host_env();
    memset(&sc, 0, sizeof(sc));
    arcade_scratch_init_mode(&sc, ARCADE_MODE_BREAKOUT);
    g_arcade_host_data.mode        = ARCADE_MODE_BREAKOUT;
    g_arcade_host_data.phase       = ARCADE_PHASE_ACTIVE;
    g_arcade_host_data.ready_seq   = 1u;
    g_arcade_host_data.scratch_ptr = (u64)(uintptr_t)&sc;
    g_mock_sm = 2u; g_mock_sid = 0u; g_mock_rec = 0u;
    g_mock_silent = AR_SILENT_OFF; g_mock_asig = AR_ASIG_ON;

    /* Stage 1 top row must be 2-hit titanium armor (hp==2), rows 1..5 glass (hp==1) */
    for (u32 c = 0u; c < AR_BRK_COLS; c++) CHECK(sc.brk.bricks[c] == 2u);
    for (u32 i = AR_BRK_COLS; i < AR_BRK_TOTAL; i++) CHECK(sc.brk.bricks[i] == 1u);

    /* Launch ball -> KindID 2 (SHA) */
    g_mock_inp.held = AR_BTN_ACTION; g_mock_inp.pressed = AR_BTN_ACTION;
    CHECK(arcade_worker_step(&sc) == 1);
    CHECK(sc.brk.serve_wait == 0u && g_mock_sfx_calls == 1u && g_mock_last_sfx_kind == 2u);
    g_mock_inp.held = 0u; g_mock_inp.pressed = 0u;

    /* Hit 2-hit armored brick[0] from open top corridor -> cracks 2->1, +20 pts, KindID 3 (KASHA)! */
    sc.brk.ball_x_q8  = (10 + 27) << 8;
    sc.brk.ball_y_q8  = 22 << 8;
    sc.brk.ball_dx_q8 = 0;
    sc.brk.ball_dy_q8 = 1024;
    g_arcade_host_data.sfx_cooldown = 0u;
    CHECK(arcade_worker_step(&sc) == 1);
    CHECK(sc.brk.bricks[0] == 1u && sc.brk.bricks_left == AR_BRK_TOTAL && sc.brk.score == 20u);
    CHECK(sc.brk.msg_code == AR_BANNER_ARMOR_CRACK);
    CHECK(g_mock_sfx_calls == 2u && g_mock_last_sfx_kind == 3u);
    CHECK(count_active_sparks(sc.brk.sparks, AR_MAX_SPARKS) >= 6u);

    /* Second hit shatters cracked brick[0] -> 1->0, +60 pts, bricks_left==59, KindID 4 (FOCUSLOCK)! */
    sc.brk.ball_x_q8  = (10 + 27) << 8;
    sc.brk.ball_y_q8  = 22 << 8;
    sc.brk.ball_dx_q8 = 0;
    sc.brk.ball_dy_q8 = 1024;
    g_arcade_host_data.sfx_cooldown = 0u;
    CHECK(arcade_worker_step(&sc) == 1);
    CHECK(sc.brk.bricks[0] == 0u && sc.brk.bricks_left == AR_BRK_TOTAL - 1u && sc.brk.score == 80u);
    CHECK(g_mock_sfx_calls == 3u && g_mock_last_sfx_kind == 4u);

    /* Falling WIDE power-up caught by paddle -> widens paddle +28 px + KindID 5 (RECSTART)! */
    sc.brk.pups[0].active = 1u;
    sc.brk.pups[0].kind   = AR_BRK_PUP_WIDE;
    sc.brk.pups[0].x_q4   = (ar_i16)((sc.brk.pad_x + 40) << 4);
    sc.brk.pups[0].y_q4   = (ar_i16)((AR_BRK_PAD_Y - 2) << 4);
    g_arcade_host_data.sfx_cooldown = 0u;
    CHECK(arcade_worker_step(&sc) == 1);
    CHECK(sc.brk.pups[0].active == 0u && sc.brk.wide_ticks == 320u);
    CHECK(ar_brk_cur_pad_w(&sc.brk) == AR_BRK_PAD_W + 28);
    CHECK(g_mock_sfx_calls == 4u && g_mock_last_sfx_kind == 5u);

    /* Render 640x480 RGBA4444 & 1024x768 ABGR8888 Breakout with metallic STBAR + armor + canary */
    {
        u16 *fb = alloc_fb16(640u, 480u, 0x0000u);
        CHECK(fb != NULL);
        CHECK(arcade_scratch_render(&sc, ARCADE_MODE_BREAKOUT, fb, 640u, 480u, 640u, 1u) == 1u);
        CHECK(check_fb16_canary(fb, 640u, 480u) == 1);
        u32 diffs = 0u;
        for (u32 i = 1u; i < 640u * 480u; i++) if (fb[i] != fb[i - 1u]) diffs++;
        CHECK(diffs > 2000u);
        free_fb16(fb);

        u32 *fb32 = alloc_fb32(1024u, 768u, 0u);
        CHECK(fb32 != NULL);
        CHECK(arcade_scratch_render(&sc, ARCADE_MODE_BREAKOUT, fb32, 1024u, 768u, 1024u, 2u) == 1u);
        CHECK(check_fb32_canary(fb32, 1024u, 768u) == 1);
        free_fb32(fb32);
    }

    /* Stage 2 spawns 2 rows of 2-hit metallic armor bricks! */
    sc.brk.stage = 2u;
    ar_brk_reset_bricks(&sc.brk);
    for (u32 c = 0u; c < AR_BRK_COLS * 2u; c++) CHECK(sc.brk.bricks[c] == 2u);
    for (u32 c = AR_BRK_COLS * 2u; c < AR_BRK_TOTAL; c++) CHECK(sc.brk.bricks[c] == 1u);

    /* Silent Mode ON silences Breakout SFX cleanly! */
    g_mock_silent = AR_SILENT_ON;
    sc.brk.serve_wait = 0u;
    sc.brk.ball_y_q8  = (AR_BRK_FIELD_H + AR_BRK_BALL_R) << 8;
    sc.brk.ball_dy_q8 = 1024;
    g_arcade_host_data.sfx_cooldown = 0u;
    CHECK(arcade_worker_step(&sc) == 1);
    CHECK(g_mock_sfx_calls == 4u && g_arcade_host_data.sfx_muted_skips == 1u);
    return 0;
}


/* =========================================================================
 * Test 10: Wave 45.1 2-Finger Capacitive Touchscreen + Vari-Angle Rotation
 * ========================================================================= */
static void make_raw_touch_pkt(u8 pkt[32], u32 slot, u32 state, ar_i16 x_w2, ar_i16 y_w3) {
    memset(pkt, 0, 32u);
    *(u32 *)(pkt + 0x00u)    = LOG_KEY_TOUCH_PANEL;
    *(ar_i16 *)(pkt + 0x04u) = y_w3;
    *(ar_i16 *)(pkt + 0x06u) = x_w2;
    *(u32 *)(pkt + 0x08u)    = state;
    *(u32 *)(pkt + 0x10u)    = slot;
}

static int test_touchscreen_2finger_and_all_games(void) {
    /* 10a. Exact Ver. 2.01 appFw 0x01797438 vari-angle LCD rotation across all 4 states */
    {
        i32 ox = 0, oy = 0;
        ar_transform_panel_xy(120, 340, 0u, 0u, &ox, &oy);
        CHECK(ox == 120 && oy == 340);
        ar_transform_panel_xy(200, 100, 1u, 0u, &ox, &oy);
        CHECK(ox == 379 && oy == 200);
        ar_transform_panel_xy(200, 100, 1u, 1u, &ox, &oy);
        CHECK(ox == 100 && oy == 439);
        ar_transform_panel_xy(200, 100, 2u, 0u, &ox, &oy);
        CHECK(ox == 100 && oy == 439);
        ar_transform_panel_xy(200, 100, 2u, 1u, &ox, &oy);
        CHECK(ox == 379 && oy == 200);
    }

    /* 10b. Pre-entry uncaptured release passthrough + sub-frame <33ms tap latch + 2-finger drag+tap! */
    {
        reset_host_env();
        arcade_scratch_t sc;
        memset(&sc, 0, sizeof(sc));
        arcade_scratch_init_mode(&sc, ARCADE_MODE_DOOM3D);
        g_arcade_host_data.mode        = ARCADE_MODE_DOOM3D;
        g_arcade_host_data.phase       = ARCADE_PHASE_ACTIVE;
        g_arcade_host_data.ready_seq   = 1u;
        g_arcade_host_data.scratch_ptr = (u64)(uintptr_t)&sc;
        g_mock_touch_sup = 0u;

        u8 pkt[32];
        /* Pre-entry uncaptured release on slot 3 MUST pass through (return stock_sup == 0)! */
        make_raw_touch_pkt(pkt, 3u, 0u, 200, 200);
        CHECK(arcade_hook_event((void *)0x1, LOG_KEY_TOUCH_PANEL, pkt, 1u) == 0u);
        CHECK(g_arcade_host_data.touch_events == 0u);

        /* Sub-frame (<33ms) quick tap+release BEFORE worker steps: MUST NOT be missed! */
        make_raw_touch_pkt(pkt, 0u, 1u, 320, 210);
        CHECK(arcade_hook_event((void *)0x1, LOG_KEY_TOUCH_PANEL, pkt, 1u) == 1u);
        make_raw_touch_pkt(pkt, 0u, 0u, 322, 211);
        CHECK(arcade_hook_event((void *)0x1, LOG_KEY_TOUCH_PANEL, pkt, 1u) == 1u);
        CHECK(arcade_worker_step(&sc) == 1);
        CHECK(sc.doom.ammo == 15u && sc.doom.fire_ticks == 14u); /* Fired shotgun on sub-frame tap! */

        /* Wait out fire cooldown, then test Two-Handed DOOM:
         * Finger 0 drags right (+24 px) & up (-12 px) while Finger 1 taps to fire! */
        for (u32 t = 0u; t < 15u; t++) CHECK(arcade_worker_step(&sc) == 1);
        u32 ang_before = sc.doom.ang10;
        i32 px_before  = sc.doom.px_q12;

        make_raw_touch_pkt(pkt, 0u, 1u, 140, 260);
        CHECK(arcade_hook_event((void *)0x1, LOG_KEY_TOUCH_PANEL, pkt, 1u) == 1u);
        make_raw_touch_pkt(pkt, 0u, 2u, 164, 248); /* dx=+24, dy=-12 */
        CHECK(arcade_hook_event((void *)0x1, LOG_KEY_TOUCH_PANEL, pkt, 1u) == 1u);
        make_raw_touch_pkt(pkt, 1u, 1u, 520, 240); /* 2nd thumb tap to fire! */
        CHECK(arcade_hook_event((void *)0x1, LOG_KEY_TOUCH_PANEL, pkt, 1u) == 1u);

        CHECK(arcade_worker_step(&sc) == 1);
        CHECK(sc.doom.ang10 != ang_before);
        CHECK(sc.doom.px_q12 > px_before);
        CHECK(sc.doom.ammo == 14u && sc.doom.fire_ticks == 14u); /* Turned + Walked + Fired simultaneously! */

        make_raw_touch_pkt(pkt, 1u, 0u, 520, 240);
        CHECK(arcade_hook_event((void *)0x1, LOG_KEY_TOUCH_PANEL, pkt, 1u) == 1u);
        make_raw_touch_pkt(pkt, 0u, 0u, 164, 248);
        CHECK(arcade_hook_event((void *)0x1, LOG_KEY_TOUCH_PANEL, pkt, 1u) == 1u);
        /* Because Finger 0 dragged 24 px (> 20 px), releasing Finger 0 MUST NOT emit a spurious tap! */
        arcade_input_t drained;
        memset(&drained, 0, sizeof(drained));
        ar_touch_drain_tick(&g_arcade_host_data.touch_tr, &drained);
        CHECK(drained.touch_tap == 0u);

        /* Top-left corner tap [0..155, 0..47] toggles DOOM Automap; STBAR right well toggles Mute! */
        make_raw_touch_pkt(pkt, 0u, 1u, 40, 20);
        (void)arcade_hook_event((void *)0x1, LOG_KEY_TOUCH_PANEL, pkt, 1u);
        make_raw_touch_pkt(pkt, 0u, 0u, 40, 20);
        (void)arcade_hook_event((void *)0x1, LOG_KEY_TOUCH_PANEL, pkt, 1u);
        CHECK(arcade_worker_step(&sc) == 1);
        CHECK(sc.doom.automap_on == 1u);

        make_raw_touch_pkt(pkt, 0u, 1u, 560, 448);
        (void)arcade_hook_event((void *)0x1, LOG_KEY_TOUCH_PANEL, pkt, 1u);
        make_raw_touch_pkt(pkt, 0u, 0u, 560, 448);
        (void)arcade_hook_event((void *)0x1, LOG_KEY_TOUCH_PANEL, pkt, 1u);
        CHECK(arcade_worker_step(&sc) == 1);
        CHECK(sc.doom.sfx_muted == 1u);

        /* 10b-2 (Wave 45.1 live silicon regression): Sony MOVE state != 2 (e.g. state==3) AND
         * repeated state==1 while finger held MUST drive drag/walk (NEVER release & misfire shot!),
         * and holding a dragged finger up MUST walk continuously via Virtual Analog Thumbstick! */
        sc.doom.automap_on = 0u;
        sc.doom.ang10      = 0u; /* Facing pure +X */
        sc.doom.px_q12     = (2 * AR_Q12) + 1200;
        sc.doom.py_q12     = (7 * AR_Q12) + 2048;
        u32 ammo_before    = sc.doom.ammo;
        i32 walk_x0        = sc.doom.px_q12;
        make_raw_touch_pkt(pkt, 0u, 1u, 220, 300); /* Press */
        CHECK(arcade_hook_event((void *)0x1, LOG_KEY_TOUCH_PANEL, pkt, 1u) == 1u);
        make_raw_touch_pkt(pkt, 0u, 3u, 220, 260); /* Sony MOVE with state=3 (dy=-40!) */
        CHECK(arcade_hook_event((void *)0x1, LOG_KEY_TOUCH_PANEL, pkt, 1u) == 1u);
        make_raw_touch_pkt(pkt, 0u, 1u, 220, 240); /* Repeated state=1 while down (dy=-20 more!) */
        CHECK(arcade_hook_event((void *)0x1, LOG_KEY_TOUCH_PANEL, pkt, 1u) == 1u);
        CHECK(g_arcade_host_data.touch_move_events >= 2u);
        CHECK(g_arcade_host_data.touch_tr.pri_down == 1u);
        CHECK(g_arcade_host_data.touch_tr.tap_latch == 0u); /* NEVER spurious tap! */

        /* Tick 1 consumes swipe + drag; Ticks 2..5 have touch_dy==0 while finger stays held up
         * -> Doomguy MUST keep walking forward smoothly on EVERY held tick! */
        CHECK(arcade_worker_step(&sc) == 1);
        CHECK(sc.doom.ammo == ammo_before);
        CHECK(sc.doom.stick_active == 1u);
        i32 walk_x1 = sc.doom.px_q12;
        CHECK(walk_x1 > walk_x0);
        for (u32 t = 0u; t < 4u; t++) {
            i32 prev_x = sc.doom.px_q12;
            CHECK(arcade_worker_step(&sc) == 1);
            CHECK(sc.doom.px_q12 > prev_x); /* Sustained virtual-stick walk while held! */
            CHECK(sc.doom.stick_active == 1u);
        }
        /* Render with active virtual thumbstick on 640x480 -> 0 canary corruption */
        {
            u16 *fb16 = alloc_fb16(640u, 480u, 0x0000u);
            CHECK(fb16 != NULL);
            CHECK(arcade_scratch_render(&sc, ARCADE_MODE_DOOM3D, fb16, 640u, 480u, 640u, 1u) == 1u);
            CHECK(check_fb16_canary(fb16, 640u, 480u) == 1);
            free_fb16(fb16);
        }
        /* Release after 60px drag -> clears stick_active & emits ZERO spurious shot! */
        make_raw_touch_pkt(pkt, 0u, 0u, 220, 240);
        CHECK(arcade_hook_event((void *)0x1, LOG_KEY_TOUCH_PANEL, pkt, 1u) == 1u);
        CHECK(arcade_worker_step(&sc) == 1);
        CHECK(sc.doom.stick_active == 0u);
        CHECK(sc.doom.ammo == ammo_before);
    }

    /* 10c. Lens Breakout 1:1 touch paddle tracking & tap serve + Cinema Snake swipe/tap + Rain surge */
    {
        arcade_scratch_t sc;
        arcade_input_t inp;
        memset(&sc, 0, sizeof(sc));
        arcade_scratch_init_mode(&sc, ARCADE_MODE_BREAKOUT);
        memset(&inp, 0, sizeof(inp));
        inp.touch_down = 1u;
        inp.touch_x    = 460;
        inp.touch_y    = 320;
        inp.touch_tap  = 1u;
        arcade_scratch_step(&sc, ARCADE_MODE_BREAKOUT, &inp);
        CHECK(sc.brk.pad_x == (460 - 20) - (AR_BRK_PAD_W / 2));
        CHECK(sc.brk.serve_wait == 0u && sc.brk.sfx_pending == AR_SFX_SHOT);

        /* Cinema Snake: moving RIGHT at y=10 (py = 32 + 10*18 + 9 = 221), tap at y=80 turns UP! */
        arcade_scratch_init_mode(&sc, ARCADE_MODE_SNAKE);
        memset(&inp, 0, sizeof(inp));
        inp.touch_tap = 1u;
        inp.touch_x   = 300;
        inp.touch_y   = 80;
        for (u32 t = 0u; t < 5u; t++) {
            arcade_scratch_step(&sc, ARCADE_MODE_SNAKE, &inp);
            inp.touch_tap = 0u;
        }
        CHECK(sc.snake.dir == AR_SNAKE_DIR_UP);

        /* Now swipe LEFT (dx = -18) turns Snake LEFT! */
        inp.touch_down = 1u;
        inp.touch_dx   = -18;
        for (u32 t = 0u; t < 5u; t++) {
            arcade_scratch_step(&sc, ARCADE_MODE_SNAKE, &inp);
            inp.touch_dx = 0;
        }
        CHECK(sc.snake.dir == AR_SNAKE_DIR_LEFT);

        /* Digital Rain: tap spawns localized sparks + DATA SURGE! */
        arcade_scratch_init_mode(&sc, ARCADE_MODE_RAIN_BLACK);
        memset(&inp, 0, sizeof(inp));
        inp.touch_tap = 1u;
        inp.touch_x   = 200;
        inp.touch_y   = 150;
        arcade_scratch_step(&sc, ARCADE_MODE_RAIN_BLACK, &inp);
        CHECK(sc.rain.surge_ticks == 18u && sc.rain.surge_count == 1u);
        CHECK(count_active_sparks(sc.rain.sparks, AR_MAX_SPARKS) >= 8u);
    }
    return 0;
}

static int save_fb16_as_ppm(const u16 *fb, u32 w, u32 h, const char *path) {
    FILE *fp = fopen(path, "wb");
    if (!fp) return 1;
    fprintf(fp, "P6\n%u %u\n255\n", w, h);
    for (u32 i = 0u; i < w * h; i++) {
        u16 px = fb[i];
        u8 rgb[3];
        rgb[0] = (u8)(((px >> 12u) & 0xFu) * 17u);
        rgb[1] = (u8)(((px >>  8u) & 0xFu) * 17u);
        rgb[2] = (u8)(((px >>  4u) & 0xFu) * 17u);
        if (fwrite(rgb, 1u, 3u, fp) != 3u) { fclose(fp); return 1; }
    }
    fclose(fp);
    return 0;
}

static int write_rain_preview_ppm(const char *path) {
    arcade_scratch_t sc;
    memset(&sc, 0, sizeof(sc));
    arcade_scratch_init_mode(&sc, ARCADE_MODE_RAIN_BLACK);
    arcade_input_t inp;
    memset(&inp, 0, sizeof(inp));
    for (u32 t = 0u; t < 24u; t++) arcade_scratch_step(&sc, ARCADE_MODE_RAIN_BLACK, &inp);
    inp.pressed = AR_BTN_UP | AR_BTN_ACTION;
    arcade_scratch_step(&sc, ARCADE_MODE_RAIN_BLACK, &inp);
    memset(&inp, 0, sizeof(inp));
    for (u32 t = 0u; t < 6u; t++) arcade_scratch_step(&sc, ARCADE_MODE_RAIN_BLACK, &inp);

    u16 *fb = alloc_fb16(640u, 480u, 0x0000u);
    if (!fb) return 1;
    int rc = 1;
    if (arcade_scratch_render(&sc, ARCADE_MODE_RAIN_BLACK, fb, 640u, 480u, 640u, 1u) == 1u &&
        check_fb16_canary(fb, 640u, 480u) == 1) {
        rc = save_fb16_as_ppm(fb, 640u, 480u, path);
    }
    free_fb16(fb);
    return rc;
}

static int write_snake_preview_ppm(const char *path) {
    arcade_scratch_t sc;
    memset(&sc, 0, sizeof(sc));
    arcade_scratch_init_mode(&sc, ARCADE_MODE_SNAKE);
    /* Stage iconic live Cinema Snake action frame: long coiled 3D-beveled emerald snake,
     * directional eyes + flicking forked tongue approaching crimson apple, active Golden Reel,
     * 3X COMBO flash banner, spark burst & live reactive Viper Mascot STBAR! */
    static const u8 sx[14] = { 18,17,16,15,14,13,12,12,12,12,11,10,9,8 };
    static const u8 sy[14] = {  9, 9, 9, 9, 9, 9, 9,10,11,12,12,12,12,12 };
    sc.snake.len               = 14u;
    sc.snake.dir               = AR_SNAKE_DIR_RIGHT;
    sc.snake.next_dir          = AR_SNAKE_DIR_RIGHT;
    for (u32 i = 0u; i < 14u; i++) { sc.snake.body_x[i] = sx[i]; sc.snake.body_y[i] = sy[i]; }
    sc.snake.food_x            = 21u;
    sc.snake.food_y            = 9u;
    sc.snake.bonus_active      = 1u;
    sc.snake.bonus_x           = 25u;
    sc.snake.bonus_y           = 5u;
    sc.snake.bonus_ticks       = 108u;
    sc.snake.score             = 240u;
    sc.snake.high_score        = 480u;
    sc.snake.combo             = 3u;
    sc.snake.combo_ticks       = 60u;
    sc.snake.step_div          = 3u;
    sc.snake.eat_flash_ticks   = 8u;
    sc.snake.bonus_flash_ticks = 4u;
    sc.snake.msg_code          = AR_BANNER_COMBO_3X;
    sc.snake.msg_ticks         = 24u;
    sc.snake.tick              = 16u;
    ar_sparks_spawn(sc.snake.sparks, &sc.snake.rng, 21 * 18 + 9, 9 * 18 + 9, 12u, AR_PAIR16(0xFF7Fu, 0xF44Fu));
    for (u32 st = 0u; st < 5u; st++) ar_sparks_step(sc.snake.sparks, 0);

    u16 *fb = alloc_fb16(640u, 480u, 0x0000u);
    if (!fb) return 1;
    int rc = 1;
    if (arcade_scratch_render(&sc, ARCADE_MODE_SNAKE, fb, 640u, 480u, 640u, 1u) == 1u &&
        check_fb16_canary(fb, 640u, 480u) == 1) {
        rc = save_fb16_as_ppm(fb, 640u, 480u, path);
    }
    free_fb16(fb);
    return rc;
}

static int write_breakout_preview_ppm(const char *path) {
    arcade_scratch_t sc;
    memset(&sc, 0, sizeof(sc));
    arcade_scratch_init_mode(&sc, ARCADE_MODE_BREAKOUT);
    /* Stage iconic live Lens Breakout action frame: intact & cracked 2-hit titanium armor top row,
     * carved neon brick field, blazing 3X combo plasma ball trail, shatter spark burst,
     * falling WIDE power-up capsule, glowing knurled aperture paddle & live G-Master Iris STBAR! */
    sc.brk.serve_wait      = 0u;
    sc.brk.score           = 680u;
    sc.brk.high_score      = 1240u;
    sc.brk.stage           = 2u;
    sc.brk.lives           = 3u;
    sc.brk.combo           = 3u;
    sc.brk.pad_x           = 254;
    sc.brk.pad_flash_ticks = 6u;
    sc.brk.msg_code        = AR_BANNER_COMBO_3X;
    sc.brk.msg_ticks       = 24u;
    sc.brk.tick            = 24u;
    ar_brk_reset_bricks(&sc.brk);
    /* Carve dynamic mid-game battle channel + show cracked armored bricks (hp==1 on armor rows)! */
    sc.brk.bricks[0 * AR_BRK_COLS + 4] = 1u; /* cracked titanium */
    sc.brk.bricks[0 * AR_BRK_COLS + 5] = 1u;
    sc.brk.bricks[1 * AR_BRK_COLS + 4] = 1u;
    sc.brk.bricks[1 * AR_BRK_COLS + 5] = 0u;
    sc.brk.bricks[2 * AR_BRK_COLS + 4] = 0u;
    sc.brk.bricks[2 * AR_BRK_COLS + 5] = 0u;
    sc.brk.bricks[3 * AR_BRK_COLS + 3] = 0u;
    sc.brk.bricks[3 * AR_BRK_COLS + 4] = 0u;
    sc.brk.bricks[3 * AR_BRK_COLS + 5] = 0u;
    sc.brk.bricks[4 * AR_BRK_COLS + 4] = 0u;
    sc.brk.bricks[4 * AR_BRK_COLS + 5] = 0u;
    sc.brk.bricks[4 * AR_BRK_COLS + 6] = 0u;
    sc.brk.bricks[5 * AR_BRK_COLS + 4] = 0u;
    sc.brk.bricks[5 * AR_BRK_COLS + 5] = 0u;
    /* Ball arcing downward-right with fiery 3X trail */
    sc.brk.ball_x_q8 = 312 << 8;
    sc.brk.ball_y_q8 = 196 << 8;
    sc.brk.trail_x[0] = 288; sc.brk.trail_y[0] = 152;
    sc.brk.trail_x[1] = 296; sc.brk.trail_y[1] = 166;
    sc.brk.trail_x[2] = 304; sc.brk.trail_y[2] = 180;
    sc.brk.trail_x[3] = 310; sc.brk.trail_y[3] = 191;
    sc.brk.trail_idx  = 0u;
    /* Active falling WIDE & BONUS capsules */
    sc.brk.pups[0].active = 1u; sc.brk.pups[0].kind = AR_BRK_PUP_WIDE;
    sc.brk.pups[0].x_q4   = (ar_i16)(236 << 4); sc.brk.pups[0].y_q4 = (ar_i16)(262 << 4);
    sc.brk.pups[1].active = 1u; sc.brk.pups[1].kind = AR_BRK_PUP_BONUS;
    sc.brk.pups[1].x_q4   = (ar_i16)(392 << 4); sc.brk.pups[1].y_q4 = (ar_i16)(226 << 4);
    /* Active brick shatter spark burst */
    ar_sparks_spawn(sc.brk.sparks, &sc.brk.rng, 324, 96, 14u, AR_PAIR16(0xFE4Fu, 0xF34Fu));
    for (u32 st = 0u; st < 5u; st++) ar_sparks_step(sc.brk.sparks, 2);

    u16 *fb = alloc_fb16(640u, 480u, 0x0000u);
    if (!fb) return 1;
    int rc = 1;
    if (arcade_scratch_render(&sc, ARCADE_MODE_BREAKOUT, fb, 640u, 480u, 640u, 1u) == 1u &&
        check_fb16_canary(fb, 640u, 480u) == 1) {
        rc = save_fb16_as_ppm(fb, 640u, 480u, path);
    }
    free_fb16(fb);
    return rc;
}

static int write_doom_preview_ppm(const char *path) {
    arcade_scratch_t sc;
    memset(&sc, 0, sizeof(sc));
    arcade_scratch_init_mode(&sc, ARCADE_MODE_DOOM3D);

    /* Stage iconic live E1M1 combat moment right at Hangar spawn looking East:
     * - STARTAN riveted panels left, Phobos overcast mountain courtyard & stone bricks mid-left
     * - Glowing green CRT computer terminals on E1M1 royal blue carpet right
     * - Parted hazard-striped ribbed Blast Door dead ahead showing East corridor
     * - Attacking Imp hurling a glowing orange fireball + Zombieman + Medkit + Shotgun Shells
     * - First-person Shotgun + metallic beveled DOOM STBAR + Doomguy mugshot & big red numerals! */
    sc.doom.px_q12 = (2 * AR_Q12) + 1800;
    sc.doom.py_q12 = (7 * AR_Q12) + 2048;
    sc.doom.ang10  = 0u;
    sc.doom.hp     = 88u;
    sc.doom.armor  = 50u;
    sc.doom.ammo   = 15u;
    sc.doom.kills  = 3u;
    sc.doom.wave   = 1u;
    sc.doom.tick   = 12u;
    sc.doom.doors[0].state   = AR_DOOR_OPENING;
    sc.doom.doors[0].open_q8 = 84u; /* Smoothly parting blast doors! */
    sc.doom.enemies[0].x_q12 = (6 * AR_Q12) + 400;
    sc.doom.enemies[0].y_q12 = (6 * AR_Q12) + 2800;
    sc.doom.enemies[0].atk_ticks = 8u; /* Imp raising fiery claws! */
    sc.doom.enemies[1].x_q12 = (6 * AR_Q12) + 3200;
    sc.doom.enemies[1].y_q12 = (8 * AR_Q12) + 600;
    sc.doom.projs[0].active  = 1u;
    sc.doom.projs[0].kind    = AR_ENEMY_IMP;
    sc.doom.projs[0].ttl     = 40u;
    sc.doom.projs[0].x_q12   = (4 * AR_Q12) + 3400;
    sc.doom.projs[0].y_q12   = (7 * AR_Q12) + 400;
    sc.doom.fire_ticks       = 13u; /* Active shotgun blast muzzle flash! */
    sc.doom.flash_ticks      = 3u;

    u16 *fb = alloc_fb16(640u, 480u, 0x0000u);
    if (!fb) return 1;
    if (arcade_scratch_render(&sc, ARCADE_MODE_DOOM3D, fb, 640u, 480u, 640u, 1u) != 1u ||
        check_fb16_canary(fb, 640u, 480u) != 1) {
        free_fb16(fb);
        return 1;
    }
    FILE *fp = fopen(path, "wb");
    if (!fp) { free_fb16(fb); return 1; }
    fprintf(fp, "P6\n640 480\n255\n");
    for (u32 i = 0u; i < 640u * 480u; i++) {
        u16 px = fb[i];
        u8 rgb[3];
        rgb[0] = (u8)(((px >> 12u) & 0xFu) * 17u);
        rgb[1] = (u8)(((px >>  8u) & 0xFu) * 17u);
        rgb[2] = (u8)(((px >>  4u) & 0xFu) * 17u);
        if (fwrite(rgb, 1u, 3u, fp) != 3u) { fclose(fp); free_fb16(fb); return 1; }
    }
    fclose(fp);
    free_fb16(fb);
    return 0;
}

int main(int argc, char **argv) {
    if (test_doom_raycaster_exhaustive() != 0) return 1;
    if (test_digital_rain_and_liveview() != 0) return 1;
    if (test_cinema_snake() != 0) return 1;
    if (test_lens_breakout() != 0) return 1;
    if (test_infrainput_ro_and_auto_exit() != 0) return 1;
    if (test_key_guard_swallow_and_passthrough() != 0) return 1;
    if (test_cp_widget_hide_and_restore() != 0) return 1;
    if (test_sfx_hardware_gate_and_mute() != 0) return 1;
    if (test_all_games_polish_and_sfx() != 0) return 1;
    if (test_touchscreen_2finger_and_all_games() != 0) return 1;
#if defined(__aarch64__) && defined(__linux__) && defined(ARCD_HAS_CAVE_BYTES)
    if (run_real_aarch64_cave_exec_test() != 0) return 1;
#endif
    for (int i = 1; i + 1 < argc; i++) {
        if (strcmp(argv[i], "--preview") == 0) {
            if (write_doom_preview_ppm(argv[i + 1]) != 0) {
                fprintf(stderr, "FAIL: could not write doom preview PPM to %s\n", argv[i + 1]);
                return 1;
            }
        } else if (strcmp(argv[i], "--preview-rain") == 0) {
            if (write_rain_preview_ppm(argv[i + 1]) != 0) {
                fprintf(stderr, "FAIL: could not write rain preview PPM to %s\n", argv[i + 1]);
                return 1;
            }
        } else if (strcmp(argv[i], "--preview-snake") == 0) {
            if (write_snake_preview_ppm(argv[i + 1]) != 0) {
                fprintf(stderr, "FAIL: could not write snake preview PPM to %s\n", argv[i + 1]);
                return 1;
            }
        } else if (strcmp(argv[i], "--preview-breakout") == 0) {
            if (write_breakout_preview_ppm(argv[i + 1]) != 0) {
                fprintf(stderr, "FAIL: could not write breakout preview PPM to %s\n", argv[i + 1]);
                return 1;
            }
        }
    }
    printf("ALL %d UNIT ASSERTIONS PASSED (Authentic E1M1 DOOM + Digital Rain CRT + LiveView + Cinema Snake + Lens Breakout + Unified Gated SFX + Key-Guard + CP Widget + Auto-Exit)\n",
           g_asserts);
    return 0;
}
